SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
SWIFT_USE_SSH ?= "0"
SWIFT_USE_GITHUB_TOKEN ?= "0"

SWIFT_DEPENDENCY_REPOS_DIR = "${DL_DIR}/swift-project"
SWIFT_CHECKOUT_CONFIG = "${THISDIR}/files/checkout-config.json"

def swift_uses_checkout_config(d):
    return d.getVar("SWIFT_USE_CHECKOUT_CONFIG") == "1"

def swift_mirror_path(url, d):
    import bb.data, bb.fetch2
    if "://" in url:
        rest = url.split("://", 1)[1].split("@", 1)[-1]
    else:
        rest = url.split("@", 1)[-1].replace(":", "/", 1)
    data = bb.data.createCopy(d)
    data.setVar("SRCREV_swift-mirror", "0" * 40)
    giturl = "git://" + rest + ";protocol=https;nobranch=1;name=swift-mirror"
    return bb.fetch2.FetchData(giturl, data).localpath

def swift_url(d):
    from bb.fetch2 import URI
    for entry in (d.getVar("SRC_URI") or "").split():
        uri = URI(entry)
        if uri.scheme == "git" and uri.params.get("name") == "swift":
            return "https://" + uri.hostname + uri.path
    bb.fatal("no git entry named swift in SRC_URI")

SWIFT_MIRROR = "${@swift_mirror_path(swift_url(d), d)}"

def swift_https_url(url):
    if "://" in url:
        scheme, rest = url.split("://", 1)
        return scheme + "://" + rest.split("@", 1)[-1]
    return "https://" + url.split("@", 1)[-1].replace(":", "/", 1)

def swift_checkout_command(d, clone_flag="--clone"):
    command = ["./utils/update-checkout", clone_flag]
    if swift_uses_checkout_config(d):
        command += ["--scheme", "repro", "--config", d.getVar("SWIFT_CHECKOUT_CONFIG")]
    else:
        command += ["--tag", d.getVar("SWIFT_CHECKOUT_TAG")]
    return command

def swift_checkout_pin(d):
    if swift_uses_checkout_config(d):
        import json
        with open(d.getVar("SWIFT_CHECKOUT_CONFIG")) as f:
            return json.load(f)["branch-schemes"]["repro"]["repos"]["swift"]
    return d.getVar("SWIFT_CHECKOUT_TAG")

def swift_git_env(d):
    import base64, os
    env = dict(os.environ)
    clone_flag = "--clone"
    if d.getVar("SWIFT_USE_SSH") == "1":
        clone_flag = "--clone-with-ssh"
        if os.environ.get("SSH_KEY_FILE_PATH"):
            env["GIT_SSH_COMMAND"] = "ssh -i %s -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new" % os.environ["SSH_KEY_FILE_PATH"]
    elif d.getVar("SWIFT_USE_GITHUB_TOKEN") == "1":
        env["GIT_CONFIG_GLOBAL"] = "/dev/null"
        env["GIT_CONFIG_COUNT"] = "1"
        env["GIT_CONFIG_KEY_0"] = "http.https://github.com/.extraheader"
        env["GIT_CONFIG_VALUE_0"] = "AUTHORIZATION: basic " + base64.b64encode(("x-access-token:" + os.environ.get("GITHUB_TOKEN", "")).encode()).decode()
    return env, clone_flag

def swift_remote_url(url, d):
    if d.getVar("SWIFT_USE_SSH") == "1" and url.startswith("https://github.com/"):
        return "git@github.com:" + url[len("https://github.com/"):]
    return url

def swift_repo_origin(repo):
    import subprocess
    return subprocess.check_output(["git", "-C", repo, "remote", "get-url", "origin"]).decode().strip()

def swift_dependency_repos(directory):
    for key in sorted(os.listdir(directory)):
        repo = os.path.join(directory, key)
        if key != "swift" and os.path.isdir(os.path.join(repo, ".git")):
            yield repo

def swift_dependency_repos_cleanup(directory, env):
    import bb
    bb.process.run("find %s -path '*/.git/*' -name '*.lock' -delete" % directory, shell=True, env=env)
    for repo in swift_dependency_repos(directory):
        bb.process.run(["git", "-C", repo, "reset", "--hard", "HEAD"], env=env)
        bb.process.run(["git", "-C", repo, "clean", "-fdx"], env=env)

def swift_checkout_lock(d):
    import os
    import bb.utils
    return bb.utils.lockfile(os.path.join(d.getVar("DL_DIR"), "swift-checkout.lock"))

do_fetch[postfuncs] += "swift_fetch_checkout"
python swift_fetch_checkout() {
    import os, subprocess
    import bb

    lf = swift_checkout_lock(d)
    try:
        project = d.getVar("SWIFT_DEPENDENCY_REPOS_DIR")
        bb.utils.mkdirhier(project)

        env, clone_flag = swift_git_env(d)

        swift = os.path.join(project, "swift")
        if not os.path.isdir(os.path.join(swift, ".git")):
            bb.process.run(["git", "clone", d.getVar("SWIFT_MIRROR"), swift], env=env)

        # cleanup in case command was aborted
        swift_dependency_repos_cleanup(project, env)

        dependencies = list(swift_dependency_repos(project))

        bb.process.run(swift_checkout_command(d, clone_flag), cwd=swift, env=env)
        bb.process.run(["git", "checkout", swift_checkout_pin(d)], cwd=swift, env=env)

        for each_dependency in dependencies:
            mirror = swift_mirror_path(swift_repo_origin(each_dependency), d)
            bb.process.run(["git", "-C", each_dependency, "branch", "-f", "oe-checkout", "HEAD"], env=env)
            if not os.path.isdir(mirror):
                bb.process.run(["git", "clone", "--mirror", each_dependency, mirror], env=env)
            bb.process.run(["git", "--git-dir", mirror, "fetch", each_dependency,
                            "+refs/heads/*:refs/heads/*",
                            "+refs/tags/*:refs/tags/*",
                            "+refs/remotes/origin/*:refs/remotes/origin/*"], env=env)
            refs = subprocess.check_output(["git", "--git-dir", mirror, "for-each-ref",
                                            "--format=%(refname)", "refs/remotes/origin/"], env=env).decode().split()
            for ref in refs:
                branch = ref.split("/", 3)[-1]
                if branch != "HEAD":
                    bb.process.run(["git", "--git-dir", mirror, "update-ref", "refs/heads/" + branch, ref], env=env)
    finally:
        bb.utils.unlockfile(lf)
}

do_unpack[postfuncs] += "swift_unpack_checkout"
python swift_unpack_checkout() {
    import os, subprocess

    lf = swift_checkout_lock(d)
    try:
        subprocess.run(["git", "-C", d.getVar("S"), "remote", "set-url", "origin", "file://" + d.getVar("SWIFT_MIRROR")], check=True)

        urls = [swift_https_url(swift_repo_origin(repo))
                for repo in swift_dependency_repos(d.getVar("SWIFT_DEPENDENCY_REPOS_DIR"))]

        env = dict(os.environ)
        env["GIT_CONFIG_GLOBAL"] = "/dev/null"
        count = 0
        for url in urls:
            env["GIT_CONFIG_KEY_%d" % count] = "url.%s.insteadOf" % swift_mirror_path(url, d)
            env["GIT_CONFIG_VALUE_%d" % count] = url
            count += 1
        env["GIT_CONFIG_COUNT"] = str(count)

        subprocess.run(swift_checkout_command(d), cwd=d.getVar("S"), env=env, check=True)

        for repo, url in zip(swift_dependency_repos(d.getVar("UNPACKDIR")), urls):
            subprocess.run(["git", "-C", repo, "remote", "set-url", "origin", swift_remote_url(url, d)], check=True)
        subprocess.run(["git", "-C", d.getVar("S"), "remote", "set-url", "origin", swift_remote_url(swift_url(d), d)], check=True)
    finally:
        bb.utils.unlockfile(lf)
}
