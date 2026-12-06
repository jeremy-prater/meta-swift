# THE BOOTSTRAP TOOLCHAIN'S OWN VERSION -- deliberately decoupled from
# swift-version.inc (the version actually being shipped).
#
# Why they must differ: swiftlang/swift commit e3641f68cc2 (2026-01-22) makes
# a host Swift compiler MANDATORY for building the compiler, so from 6.4 on
# there is no Swift-free bootstrap. 6.3.x is the last series where stage 0
# builds from a C/C++ compiler alone. The bootstrap therefore stays pinned at
# 6.3.3 no matter what SWIFT_VERSION moves to, and 6.4+ is reached by using
# the 6.3.3 toolchain as its host compiler.
#
# DO NOT bump this to match SWIFT_VERSION. Raising it past 6.3.x reintroduces
# the #error and breaks the bootstrap. If it ever must move, verify first:
#   curl -sfL https://raw.githubusercontent.com/swiftlang/swift/<tag>/lib/SILOptimizer/PassManager/PassManager.cpp | grep "not supported anymore"
# An empty result means that version can still self-bootstrap.

SWIFT_BOOTSTRAP_VERSION = "6.3.3"
SWIFT_BOOTSTRAP_TAG = "swift-${SWIFT_BOOTSTRAP_VERSION}-RELEASE"
