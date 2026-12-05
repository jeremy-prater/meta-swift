# Common swift checkout: the recipe's SRC_URI fetches only the swift repo;
# utils/update-checkout obtains every sibling repository. Runs twice -- a
# --clone pass, then a plain update pass on the now-existing checkouts, which
# is the pass that reliably lands the requested tag/config pins.

SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"

do_swift_checkout[network] = "1"
do_swift_checkout() {
    cd ${S}
    git fetch

    if [ "${SWIFT_USE_CHECKOUT_CONFIG}" = "1" ]; then
        CHECKOUT_CONFIG="${UNPACKDIR}/checkout-config.json"
        ./utils/update-checkout --clone --scheme repro --config "${CHECKOUT_CONFIG}"
        ./utils/update-checkout --scheme repro --config "${CHECKOUT_CONFIG}"
    else
        ./utils/update-checkout --clone --tag "${SWIFT_CHECKOUT_TAG}"
        ./utils/update-checkout --tag "${SWIFT_CHECKOUT_TAG}"
    fi
}

addtask swift_checkout after do_unpack before do_patch
