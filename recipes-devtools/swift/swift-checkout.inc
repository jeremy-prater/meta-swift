# Common swift checkout: the recipe's SRC_URI fetches only the swift repo;
# utils/update-checkout obtains every sibling repository. Runs twice -- a
# --clone pass, then a plain update pass on the now-existing checkouts, which
# is the pass that reliably lands the requested tag/config pins.

SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
# SSH (avoids GitHub's anonymous rate limits). Key discovery is ssh's
# default (e.g. an agent -- SSH_AUTH_SOCK is already passed through by
# bitbake); optionally pin a specific key file via SSH_KEY_FILE.
SWIFT_USE_SSH ?= "0"
SSH_KEY_FILE ?= ""
# Authenticated HTTPS with a GitHub token (requires GITHUB_TOKEN).
SWIFT_USE_GITHUB_TOKEN ?= "0"
GITHUB_TOKEN ?= ""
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
        # (url."git@github.com:".insteadOf "https://github.com/"); pin the
        # key via GIT_SSH_COMMAND when SSH_KEY_FILE is set, otherwise ssh
        # uses its default key discovery.
        CLONE_FLAG="--clone-with-ssh"
        if [ -n "${SSH_KEY_FILE}" ]; then
            export GIT_SSH_COMMAND="ssh -i ${SSH_KEY_FILE} -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new"
        fi
    elif [ "${SWIFT_USE_GITHUB_TOKEN}" = "1" ]; then
        # Authenticated HTTPS, the GitHub-Actions way: preemptive
        # AUTHORIZATION basic header with the token from the GITHUB_TOKEN
        # environment variable. No token file, no hardcoded path -- only
        # task-scoped git config. GIT_CONFIG_GLOBAL=/dev/null neutralizes a
        # global ssh url.insteadOf so the https header actually applies.
        # Export GITHUB_TOKEN and add it to BB_ENV_PASSTHROUGH_ADDITIONS
        # (e.g. 'BB_ENV_PASSTHROUGH_ADDITIONS += " GITHUB_TOKEN"' in
        # local.conf) so bitbake passes it to this task.
        export GIT_CONFIG_GLOBAL=/dev/null
        export GIT_CONFIG_COUNT=1
        export GIT_CONFIG_KEY_0="http.https://github.com/.extraheader"
        export GIT_CONFIG_VALUE_0="AUTHORIZATION: basic $(printf 'x-access-token:%s' "${GITHUB_TOKEN}" | base64 -w0)"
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
