# Common swift checkout: the recipe's SRC_URI fetches only the swift repo;
# utils/update-checkout obtains every sibling repository. Runs twice -- a
# --clone pass, then a plain update pass on the now-existing checkouts, which
# is the pass that reliably lands the requested tag/config pins.

SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
SWIFT_USE_SSH ?= "0"
# Deploy key used when SWIFT_USE_SSH = "1". Settable via SSH_KEY_FILE in the
# workspace .env (see .env.example / scripts/setup-github-ssh-key.sh in
# meta-swift-examples). Defaults to a gitignored key inside the workspace.
SSH_KEY_FILE ?= "${TOPDIR}/../.ssh/github-deploy-key"

do_swift_checkout[network] = "1"
do_swift_checkout() {
    cd ${S}
    git fetch

    CLONE_FLAG="--clone"
    if [ "${SWIFT_USE_SSH}" = "1" ]; then
        # Clone and update over SSH instead of anonymous HTTPS (avoids
        # GitHub's unauthenticated rate limiting). Everything is scoped to
        # this task: the url rewrite via GIT_CONFIG_*, and the key/host-key
        # handling via GIT_SSH_COMMAND with -F /dev/null (no user ssh
        # config, no ~/.ssh/known_hosts).
        CLONE_FLAG="--clone-with-ssh"
        export GIT_CONFIG_COUNT=1
        export GIT_CONFIG_KEY_0="url.git@github.com:.insteadOf"
        export GIT_CONFIG_VALUE_0="https://github.com/"
        export GIT_SSH_COMMAND="ssh -F /dev/null -i ${SSH_KEY_FILE} -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile=${WORKDIR}/ssh-known-hosts"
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
