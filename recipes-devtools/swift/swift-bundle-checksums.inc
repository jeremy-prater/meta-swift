# SHA256 checksums for the swift.org prebuilt host toolchain bundles
# (download.swift.org, ubi9). Shared by swift-native.bb (keyed on
# HOST_ARCH) and nativesdk-swift.bb (keyed on SDK_ARCH): both pull the same
# per-arch tarball, so the hashes live in one place. Update these together
# with SWIFT_VERSION in swift-version.inc whenever the pinned release changes.
#
# swift.org only publishes x86_64 and aarch64 host bundles.
def swift_bundle_checksum(d, arch):
    sha256 = {
        "x86_64":  "aebe507508ac733fc7d21407eff59ae5f824e4e74d6caadf7b2cc38330ab4136",
        "aarch64": "ecfc278fde9d49fc52aa74a39dd5caf591994f31804d1dd9f0b44d212d9c81b4",
    }
    if arch not in sha256:
        bb.fatal('swift.org bundle: no checksum for arch {}'.format(arch))
    return sha256[arch]
