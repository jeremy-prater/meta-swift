inherit cmake
inherit swift-common

# Source-built Swift tools load libraries such as ncurses from the native
# sysroot. Their RUNPATH only covers the Swift runtime directory.
do_configure:prepend() {
    export LD_LIBRARY_PATH="${STAGING_LIBDIR_NATIVE}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
}

do_compile:prepend() {
    export LD_LIBRARY_PATH="${STAGING_LIBDIR_NATIVE}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
}

python () {
    import shlex

    def expand_swiftc_cc_flags(flags):
        flags = [['-Xcc', flag] for flag in flags]
        return sum(flags, [])

    def expand_swiftc_ld_flags(flags):
        # swiftc does not parse -Wl,a,b,c; rewrite to -Xlinker a -Xlinker b ...
        out = []
        for flag in flags:
            if flag.startswith("-Wl,"):
                for part in flag[4:].split(","):
                    out += ["-Xlinker", part]
            else:
                out.append(flag)
        return out

    def concat_flags(flags):
        return " ".join(flags)

    # ensure target-specific tune CC flags are propagated to clang and swiftc.
    # Note we are not doing this at present for LD flags, as there are none in
    # the architectures we support (and it would make the string expansion more
    # complicated).
    target_cc_arch = shlex.split(d.getVar("TARGET_CC_ARCH"))

    d.setVar("SWIFT_EXTRA_SWIFTC_CC_FLAGS", concat_flags(expand_swiftc_cc_flags(target_cc_arch)))

    # Rewrite any -Wl, comma-form tokens in TARGET_LDFLAGS (e.g. from
    # SECURITY_LDFLAGS) into -Xlinker form so swiftc passes them through to ld.
    target_ldflags = shlex.split(d.getVar("TARGET_LDFLAGS") or "")
    d.setVar("TARGET_LDFLAGS", concat_flags(expand_swiftc_ld_flags(target_ldflags)))
}

# Keep EXTRA_INCLUDE_FLAGS C-safe. The GCC libstdc++ "stdatomic.h" shim under
# usr/include/c++/<ver> is a C++-only header that expands to nothing for C,
# and clang's own stdatomic.h falls through to it via #include_next. Exposing
# those paths on the C command line therefore breaks libdispatch's C11 atomics.
EXTRA_INCLUDE_FLAGS ?= "\
    -I${STAGING_DIR_NATIVE}${libdir_native}/clang/${SWIFT_CLANG_VERSION}/include \
    -I${STAGING_DIR_TARGET}"

# SWIFT_CXX_RUNTIME=="llvm" selects the system libc++ (OE-core's libcxx recipe)
# instead of GCC's libstdc++. libc++ headers live under usr/include/c++/v1.
EXTRA_CXX_INCLUDE_FLAGS ?= "${@bb.utils.contains('SWIFT_CXX_RUNTIME', 'llvm', \
    '-stdlib=libc++ -I${STAGING_DIR_TARGET}/usr/include/c++/v1', \
    '-I${STAGING_DIR_TARGET}/usr/include/c++/${SWIFT_GCC_VERSION}/${TARGET_SYS} -I${STAGING_DIR_TARGET}/usr/include/c++/${SWIFT_GCC_VERSION}', d)}"

# not supported by clang
DEBUG_PREFIX_MAP:remove = "-fcanon-prefix-map"

HOST_CC_ARCH:prepend = "-target ${SWIFT_TARGET_NAME} "

################################################################################
# NOTE: The host running bitbake must have lld available and the following     #
# must be added to the local.conf file:                                        #
#                                                                              #
# HOSTTOOLS:append = " ld.lld"                                                 #
#                                                                              #
################################################################################

# Add build-id to generated binaries
TARGET_LDFLAGS:append = " -Xlinker --build-id=sha1"

# Use Apple's provided clang (it understands Apple's custom compiler flags)
# Made available via the virtual/swift-native provider.
OECMAKE_C_COMPILER = "clang"
OECMAKE_CXX_COMPILER = "clang++"

# Point clang to where the C++ runtime is for our target arch
RUNTIME_FLAGS = "${TARGET_CC_ARCH} -w -fuse-ld=lld -B${STAGING_DIR_TARGET}${libdir}/${TARGET_SYS}/${SWIFT_GCC_VERSION}"
TARGET_LDFLAGS:append = " ${TARGET_LD_ARCH} -L${STAGING_DIR_TARGET}${libdir}/${TARGET_SYS}/${SWIFT_GCC_VERSION}"

# Remove unsupported linker flags
TARGET_LDFLAGS:remove = "-Wl,-O1"
TARGET_LDFLAGS:remove = "-Wl,--hash-style=gnu"
TARGET_LDFLAGS:remove = "-Wl,--as-needed"

# Disable prefix map since we're not using GCC
DEBUG_PREFIX_MAP = ""

OECMAKE_C_FLAGS:append = " ${RUNTIME_FLAGS} ${EXTRA_INCLUDE_FLAGS}"
# Under libc++, EXTRA_CXX_INCLUDE_FLAGS must precede EXTRA_INCLUDE_FLAGS so
# libc++'s header wrappers (c++/v1/{cstddef,cfloat,...}) win on search order.
# Under libstdc++, keep the original order (EXTRA_INCLUDE_FLAGS first) to avoid
# reopening the libstdcxx `std` module chain that the libstdc++-trap patches fix.
OECMAKE_CXX_ORDERED_INCLUDE_FLAGS = "${@bb.utils.contains('SWIFT_CXX_RUNTIME', 'llvm', \
    '${EXTRA_CXX_INCLUDE_FLAGS} ${EXTRA_INCLUDE_FLAGS}', \
    '${EXTRA_INCLUDE_FLAGS} ${EXTRA_CXX_INCLUDE_FLAGS}', d)}"
OECMAKE_CXX_FLAGS:append = " ${RUNTIME_FLAGS} ${OECMAKE_CXX_ORDERED_INCLUDE_FLAGS} -Wno-invalid-constexpr"
OECMAKE_ASM_FLAGS:append = " ${RUNTIME_FLAGS} ${EXTRA_INCLUDE_FLAGS}"

SWIFTC_BIN = "${STAGING_DIR_NATIVE}/usr/bin/swiftc"

EXTRA_OECMAKE:append = " -DCMAKE_Swift_COMPILER=${SWIFTC_BIN}"
EXTRA_OECMAKE:append = " -DCMAKE_SWIFT_COMPILER=${SWIFTC_BIN}"
EXTRA_OECMAKE:append = ' -DCMAKE_Swift_FLAGS="${SWIFT_FLAGS}"'
EXTRA_OECMAKE:append = " -DSWIFT_USE_LINKER=lld"
EXTRA_OECMAKE:append = " -DLLVM_USE_LINKER=lld"
EXTRA_OECMAKE:append = " -DLLVM_DIR=${HOST_LLVM_PATH}/cmake/llvm"
EXTRA_OECMAKE:append = " -DLLVM_BUILD_LIBRARY_DIR=${HOST_LLVM_PATH}"

# CMake optimises Swift only by build type: -O comes from CMAKE_Swift_FLAGS_RELEASE.
# OE's cmake class leaves the build type unset and optimises C through CFLAGS, which
# swiftc does not read, so without this Swift is compiled at -Onone.
SWIFT_CMAKE_BUILD_TYPE ?= "${@['Release', 'Debug'][d.getVar('DEBUG_BUILD') == '1']}"
EXTRA_OECMAKE:append = " -DCMAKE_BUILD_TYPE=${SWIFT_CMAKE_BUILD_TYPE}"

# Additional parameters to pass to swiftc
EXTRA_SWIFTC_FLAGS ??= ""

SWIFT_FLAGS = "-target ${SWIFT_TARGET_NAME} -use-ld=lld \
    -resource-dir ${STAGING_DIR_TARGET}${libdir}/swift \
    -module-cache-path ${B}/${BUILD_MODE}/ModuleCache \
    -Xclang-linker -B${STAGING_DIR_TARGET}${libdir} \
    -Xclang-linker -B${STAGING_DIR_TARGET}${libdir}/${TARGET_SYS}/${SWIFT_GCC_VERSION} \
    ${SWIFT_EXTRA_SWIFTC_CC_FLAGS} \
    -I${STAGING_DIR_NATIVE}${libdir_native}/${TARGET_SYS}/gcc/${TARGET_SYS}/${SWIFT_GCC_VERSION}/include \
    -I${STAGING_DIR_NATIVE}${libdir_native}/${TARGET_SYS}/gcc/${TARGET_SYS}/${SWIFT_GCC_VERSION}/include-fixed \
    -I${STAGING_DIR_NATIVE}${libdir_native}/clang/${SWIFT_CLANG_VERSION}/include \
    -I${STAGING_DIR_NATIVE}${libdir_native}/clang/${SWIFT_CLANG_VERSION}/include-fixed \
    -Xcc -I${STAGING_DIR_NATIVE}${libdir_native}/${TARGET_SYS}/gcc/${TARGET_SYS}/${SWIFT_GCC_VERSION}/include \
    -Xcc -I${STAGING_DIR_NATIVE}${libdir_native}/${TARGET_SYS}/gcc/${TARGET_SYS}/${SWIFT_GCC_VERSION}/include-fixed \
    -Xcc -I${STAGING_DIR_NATIVE}${libdir_native}/clang/${SWIFT_CLANG_VERSION}/include \
    -Xcc -I${STAGING_DIR_NATIVE}${libdir_native}/clang/${SWIFT_CLANG_VERSION}/include-fixed \
    -L${STAGING_DIR_TARGET} \
    -L${STAGING_DIR_TARGET}${base_libdir} \
    -L${STAGING_DIR_TARGET}${libdir} \
    -L${STAGING_DIR_TARGET}${libdir}/swift \
    -L${STAGING_DIR_TARGET}${libdir}/swift/linux \
    -L${STAGING_DIR_TARGET}${libdir}/${TARGET_SYS}/${SWIFT_GCC_VERSION} \
    -sdk ${STAGING_DIR_TARGET} \
    ${EXTRA_SWIFTC_FLAGS} \
"

HOST_LLVM_PATH = "${STAGING_DIR_NATIVE}${libdir_native}"

do_configure:prepend() {
    swift_multilib_prepare_sysroot
}

do_install:append() {
    swift_multilib_install_fixup
}
