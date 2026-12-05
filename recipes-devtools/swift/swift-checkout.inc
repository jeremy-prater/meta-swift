# Common swift checkout: the recipe's SRC_URI fetches only the swift repo;
# utils/update-checkout obtains every sibling repository. Runs twice -- a
# --clone pass, then a plain update pass on the now-existing checkouts, which
# is the pass that reliably lands the requested tag/config pins.

SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
SWIFT_USE_SSH ?= "0"
# GitHub SSH key used when SWIFT_USE_SSH = "1". Defaults to the global
# ~/.ssh/id_ed25519_github; override with any other key path.
SSH_KEY_FILE ?= "${HOME}/.ssh/id_ed25519_github"
# Authenticate HTTPS git operations with a GitHub token (classic PAT,
# needs at least the public_repo scope) instead of using SSH/anonymous
# access. Takes precedence over nothing -- set exactly one of
# SWIFT_USE_SSH / SWIFT_USE_GITHUB_TOKEN to "1".
SWIFT_USE_GITHUB_TOKEN ?= "0"
GITHUB_TOKEN ?= ""

do_swift_checkout[network] = "1"
do_swift_checkout() {
    cd ${S}
    git fetch

    CLONE_FLAG="--clone"
    if [ "${SWIFT_USE_SSH}" = "1" ]; then
        # Clone and update over SSH instead of anonymous HTTPS (avoids
        # GitHub's unauthenticated rate limiting). The https -> ssh url
        # rewrite comes from the global git config
        # (url."git@github.com:".insteadOf "https://github.com/"); the key
        # is selected here via GIT_SSH_COMMAND.
        CLONE_FLAG="--clone-with-ssh"
        export GIT_SSH_COMMAND="ssh -i ${SSH_KEY_FILE} -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new"
    elif [ "${SWIFT_USE_GITHUB_TOKEN}" = "1" ]; then
        # Authenticated HTTPS: rewrite https://github.com/ to
        # https://x-access-token:TOKEN@github.com/ for every git invocation
        # in this task. GIT_CONFIG_GLOBAL replaces the user's global config
        # for the task (so a global ssh insteadOf cannot hijack the https
        # urls), and the token lives only in this task-local file.
        export GIT_CONFIG_GLOBAL=${WORKDIR}/gitconfig-token
        printf '[url "https://x-access-token:%s@github.com/"]\n\tinsteadOf = https://github.com/\n' "${GITHUB_TOKEN}" > ${GIT_CONFIG_GLOBAL}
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
