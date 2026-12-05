# Common swift checkout: the recipe's SRC_URI fetches only the swift repo;
# utils/update-checkout obtains every sibling repository. Runs twice -- a
# --clone pass, then a plain update pass on the now-existing checkouts, which
# is the pass that reliably lands the requested tag/config pins.

SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
SWIFT_USE_SSH ?= "0"

do_swift_checkout[network] = "1"
do_swift_checkout() {
    cd ${S}
    git fetch

    CLONE_FLAG="--clone"
    if [ "${SWIFT_USE_SSH}" = "1" ]; then
        # Clone and update over SSH instead of anonymous HTTPS (avoids
        # GitHub's unauthenticated rate limiting). The url rewrite is scoped
        # to this task via GIT_CONFIG_* -- no global git config changes.
        CLONE_FLAG="--clone-with-ssh"
        export GIT_CONFIG_COUNT=1
        export GIT_CONFIG_KEY_0="url.git@github.com:.insteadOf"
        export GIT_CONFIG_VALUE_0="https://github.com/"
    fi

    if [ "${SWIFT_USE_CHECKOUT_CONFIG}" = "1" ]; then
        CHECKOUT_CONFIG="${UNPACKDIR}/checkout-config.json"
        ./utils/update-checkout ${CLONE_FLAG} --scheme repro --config "${CHECKOUT_CONFIG}"
        ./utils/update-checkout --scheme repro --config "${CHECKOUT_CONFIG}"
    else
        ./utils/update-checkout ${CLONE_FLAG} --tag "${SWIFT_CHECKOUT_TAG}"
        ./utils/update-checkout --tag "${SWIFT_CHECKOUT_TAG}"
    fi
}

addtask swift_checkout after do_unpack before do_patch
