SUMMARY = "Swift native toolchain, built from source"
DESCRIPTION = "Host Swift toolchain (compiler, SwiftPM, host stdlib) built from \
upstream swiftlang sources. Bootstrapped via virtual/swift-bootstrap-native \
(the swift.org tarball by default, or swift-stage0-native for a build with no \
prebuilt Swift anywhere in it). \
Alternative provider for virtual/swift-native. The layer default is \
swift-binary-native (the prebuilt swift.org tarball); set \
PREFERRED_PROVIDER_virtual/swift-native = \"swift-native\" to select \
this recipe."
HOMEPAGE = "https://swift.org/install/"

LICENSE = "Apache-2.0"

require swift-version.inc
require swift-bootstrap-paths.inc
PV = "${SWIFT_VERSION}+git"

SWIFT_USE_CHECKOUT_CONFIG ?= "0"

python __anonymous() {
    use_checkout_config = d.getVar("SWIFT_USE_CHECKOUT_CONFIG") == "1"
    swift_version = d.getVar("SWIFT_VERSION")

    if use_checkout_config:
        d.setVar("PV", "repro")
    else:
        d.setVar("PV", swift_version)
}

FILESEXTRAPATHS:prepend := "${THISDIR}/files:"

# Only the swift repo itself is fetched here: do_swift_checkout obtains every
# other repository via utils/update-checkout (--clone --tag SWIFT_TAG, or the
# pinned 'repro' scheme when SWIFT_USE_CHECKOUT_CONFIG = "1").
SRC_URI = "\
    file://yocto-native.preset.ini \
    file://0001-llbuild-include-stdint-for-uintptr_t.patch;apply=no \
    git://github.com/swiftlang/swift.git;protocol=https;name=swift;tag=${SWIFT_TAG};nobranch=1;destsuffix=swift; \
"
SRC_URI += "${@bb.utils.contains('SWIFT_USE_CHECKOUT_CONFIG', '1', 'file://checkout-config.json', '', d)}"

# swift-bootstrap defaults to the swiftbuild engine from 6.4 on, and it
# deadlocks while planning SwiftPM's own rebuild -- CoreFoundation cannot
# create its runloop wakeup socket pair, so child-exit notifications never
# arrive and the process sits in sigsuspend() forever with zombie clang
# children. Force the legacy "native" engine, which is what meta-swift
# already uses for cross-compiling target Swift packages. patchdir is
# required: S is the swift repo, and this patches swiftpm.
SRC_URI += "file://0001-bootstrap-build-swiftpm-with-the-native-build-system.patch;patchdir=${UNPACKDIR}/swiftpm"

# Consequence of the above: with the native engine, SwiftPM 6.4 writes
# swiftmodules to a Modules/ subdirectory of the bin path while leaving the
# dynamic libraries flat, and Utilities/bootstrap's install step looks for
# both flat. Upstream evidently only exercises the bootstrap with swiftbuild.
SRC_URI += "file://0002-bootstrap-find-swiftmodules-in-the-native-engine-Modules-dir.patch;patchdir=${UNPACKDIR}/swiftpm"

# swift-driver is a second, independent entry point into the same swiftbuild
# deadlock: its build-script-helper.py drives the freshly built swift-build
# with no --build-system flag. SwiftPM exposes no environment variable for
# the engine, so every caller has to be fixed separately. These two are the
# only callers in the tree.
SRC_URI += "file://0003-swift-driver-build-with-the-native-build-system.patch;patchdir=${UNPACKDIR}/swift-driver"

# SwiftPM's bootstrap must retain the native sysroot library search path
# when running the freshly installed compiler and linker.
SRC_URI += "file://0004-bootstrap-preserve-ld-library-path.patch;patchdir=${UNPACKDIR}/swiftpm"

# Keep swift-driver's CMake dependencies on the newly built toolchain.
SRC_URI += "file://0005-swift-driver-use-toolchain-clang-for-cmake.patch;patchdir=${UNPACKDIR}/swift-driver"

SWIFT_PRESET_FILE = "${UNPACKDIR}/yocto-native.preset.ini"

LIC_FILES_CHKSUM = "file://${UNPACKDIR}/swift/LICENSE.txt;md5=f6c482a0548ea60d6c2e015776534035"

S = "${UNPACKDIR}/swift"

PROVIDES += "virtual/swift-native"

DEPENDS = "virtual/swift-bootstrap-native python3-native cmake-native ninja-native pkgconfig-native libxml2-native sqlite3-native curl-native ncurses-native rsync-native"

inherit native

do_configure[network] = "0"
do_compile[network] = "0"

do_swift_checkout[network] = "1"
do_swift_checkout() {
    cd ${S}
    git fetch

    if [ "${SWIFT_USE_CHECKOUT_CONFIG}" = "1" ]; then
        CHECKOUT_CONFIG="${WORKDIR}/checkout-config.json"
        ./utils/update-checkout --clone --scheme repro --config "${CHECKOUT_CONFIG}"
        ./utils/update-checkout --scheme repro --config "${CHECKOUT_CONFIG}"
    else
        ./utils/update-checkout --clone --tag "${SWIFT_TAG}"
        ./utils/update-checkout --tag "${SWIFT_TAG}"
    fi
}

addtask swift_checkout after do_unpack before do_patch

do_configure() {
    # llbuild is unpacked as a sibling of swift/, so apply this fix directly
    # rather than through BitBake's normal patching of ${S}.
    patch -d ${UNPACKDIR}/llbuild -p1 < ${UNPACKDIR}/0001-llbuild-include-stdint-for-uintptr_t.patch

    export PATH="${SWIFT_BOOTSTRAP_PATH}:${PATH}"

    # swift's cmake wraps its custom swiftc invocations in `cmake -E env
    # LD_LIBRARY_PATH=<bootstrap>/lib/swift/linux`, which clobbers any
    # outer LD_LIBRARY_PATH we set. The freshly-built swiftc (and its
    # earlyswiftdriver deps libSwiftDriverExecution.so, libllbuildSwift.so)
    # gain DT_NEEDED: libncurses.so.5 + libtinfo.so.5 via TSC's
    # TerminalController. Mirror every versioned shared-object from
    # ${STAGING_DIR_NATIVE}/usr/lib into the cmake-env path so the in-build
    # swiftc invocations can resolve whatever version-suffixed libs get
    # linked in.
    #
    # ABI caveat: this works only while OE-core's ncurses soname matches
    # what the Amazon Linux 2 bootstrap toolchain was built against. If
    # those diverge (e.g. OE bumps past soname 5 before the bootstrap
    # does), the symlinks still get created but dlopen will fail -- at
    # which point we'd need to vendor a compatible libncurses into
    # swift-bootstrap-native itself rather than rely on the host sysroot.
    for lib in ${STAGING_DIR_NATIVE}/usr/lib/lib*.so.*; do
        [ -e "$lib" ] || continue
        ln -sfn "$lib" ${SWIFT_BOOTSTRAP_PREFIX}/lib/swift/linux/$(basename "$lib")
    done
}

# build-script drives configure + build + install in one shot; do_install
# is responsible only for relocating the output into the staging layout.
do_compile() {
    export PATH="${SWIFT_BOOTSTRAP_PATH}:${PATH}"

    # swift-tools-support-core's TerminalController imports ncurses, so the
    # earlyswiftdriver-stage libraries (libSwiftDriverExecution.so,
    # libllbuildSwift.so) end up with DT_NEEDED: libncurses.so.5. ncurses-
    # native provides it at ${STAGING_DIR_NATIVE}/usr/lib, but that path
    # isn't on the default ld.so search path -- export it so the freshly
    # built swiftc can run during the subsequent stdlib build.
    export LD_LIBRARY_PATH="${STAGING_DIR_NATIVE}/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

    # OE's native LDFLAGS (-Wl,--enable-new-dtags etc.) land in cmake's
    # env and get passed verbatim to swiftc when libdispatch links
    # libswiftDispatch.so via Swift -- swiftc rejects bare -Wl, flags.
    # Swift's build-script manages its own linker options, so discard.
    unset LDFLAGS
    unset BUILD_LDFLAGS

    # llbuild links with -lcurses rather than a full library path. Keep the
    # native sysroot on clang's link-time search path without passing OE's
    # -Wl flags to swiftc. LD_LIBRARY_PATH above only helps at runtime.
    export LIBRARY_PATH="${STAGING_LIBDIR_NATIVE}${LIBRARY_PATH:+:$LIBRARY_PATH}"

    # SwiftPM's native engine compiles llbuild again with clang directly,
    # bypassing the CMake flags that made sqlite3.h visible.
    export CPATH="${STAGING_INCDIR_NATIVE}${CPATH:+:$CPATH}"

    # swiftpm/Utilities/bootstrap's build_with_cmake passes CMAKE_C_COMPILER
    # but not CMAKE_CXX_COMPILER, so per-dep CMake falls through to PATH and
    # picks OE's hosttools/g++ for swift-build's SWBCSupport/CLibclang.cpp
    # (which uses -fblocks, clang-only). Pair CXX with the just-built
    # clang++ that --clang-path already points at for CC.
    export CXX="${SWIFT_BOOTSTRAP_PATH}/clang++"

    # The incremental build tree is only valid for the toolchain that built
    # it: the bootstrap provider can change (tarball <-> stage0) without
    # touching do_unpack's inputs, and ninja's timestamp checks would then do
    # a tiny incremental rebuild mixing objects from different compilers --
    # observed as bogus module-package errors in one direction and raw ELF
    # garbage in the build log in the other. Key the tree on the bootstrap's
    # actual identity (and the install destdir, which build-script bakes into
    # its cmake caches) and wipe only on mismatch, so a retry after a
    # transient failure keeps its hours of completed objects.
    # NB the tree is NOT ${S}/build: build-script's workspace is the PARENT
    # of swift/ (each repo a sibling), so it builds under ${UNPACKDIR}/build.
    bootstrap_id="$(${SWIFT_BOOTSTRAP_PATH}/swiftc --version 2>&1; ${SWIFT_BOOTSTRAP_PATH}/clang --version 2>&1 | head -1; echo destdir=${WORKDIR}/dest)"
    stamp=${UNPACKDIR}/build/.oe-bootstrap-id
    if [ ! -f "$stamp" ] || [ "$(cat "$stamp")" != "$bootstrap_id" ]; then
        rm -rf ${UNPACKDIR}/build
        mkdir -p ${UNPACKDIR}/build
        printf '%s' "$bootstrap_id" > "$stamp"
    fi
    # build-script's install step fully regenerates the dest tree on every
    # run; wiping it here prevents files removed from the install set ever
    # lingering from a previous configuration.
    rm -rf ${WORKDIR}/dest

    cd ${S}
    ./utils/build-script \
        --preset-file=${SWIFT_PRESET_FILE} \
        --preset=yocto_native \
        install_destdir=${WORKDIR}/dest \
        -j ${@oe.utils.parallel_make(d) or 1}
}

do_install() {
    # build-script installs into ${WORKDIR}/dest during do_compile -- NOT
    # into ${D}, which would need do_install[cleandirs] disabled to survive
    # between tasks; a persistent ${D} is exactly what previously let a stale
    # tree be silently re-staged (mv into an existing directory NESTS rather
    # than replaces). With the default cleandirs back, ${D} is freshly wiped
    # every run; hardlink-copy the staged tree in (same filesystem, no data
    # copied) so ${WORKDIR}/dest survives for do_install-only re-runs.
    # native.bbclass's populate_sysroot only captures ${D}${STAGING_DIR_NATIVE}/.
    [ -d ${WORKDIR}/dest/usr ] || bbfatal "no build-script install tree at ${WORKDIR}/dest/usr"
    install -d ${D}${STAGING_DIR_NATIVE}
    cp -al ${WORKDIR}/dest/usr ${D}${STAGING_DIR_NATIVE}/usr
}

PACKAGES = "${PN}"
FILES:${PN} = "${bindir} ${libdir} ${includedir} ${datadir}"

INSANE_SKIP:${PN} = "already-stripped arch buildpaths dev-so file-rdeps libdir staticdev"
