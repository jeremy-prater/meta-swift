SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
SWIFT_USE_SSH ?= "0"
SWIFT_USE_GITHUB_TOKEN ?= "0"

do_swift_checkout[network] = "1"
do_swift_checkout() {
    cd ${S}
    git fetch

    CLONE_FLAG="--clone"
    if [ "${SWIFT_USE_SSH}" = "1" ]; then
        CLONE_FLAG="--clone-with-ssh"
        if [ -n "$SSH_KEY_FILE_PATH" ]; then
            export GIT_SSH_COMMAND="ssh -i $SSH_KEY_FILE_PATH -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new"
        fi
    elif [ "${SWIFT_USE_GITHUB_TOKEN}" = "1" ]; then
        export GIT_CONFIG_GLOBAL=/dev/null
        export GIT_CONFIG_COUNT=1
        export GIT_CONFIG_KEY_0="http.https://github.com/.extraheader"
        export GIT_CONFIG_VALUE_0="AUTHORIZATION: basic $(printf 'x-access-token:%s' "$GITHUB_TOKEN" | base64 -w0)"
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
