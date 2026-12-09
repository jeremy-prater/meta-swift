SWIFT_USE_CHECKOUT_CONFIG ?= "0"
SWIFT_CHECKOUT_TAG ?= "${SWIFT_TAG}"
SWIFT_USE_GITHUB_TOKEN ?= "0"

SWIFT_DEPENDENCY_REPOS_DIR = "${DL_DIR}/swift-project"
SWIFT_CHECKOUT_CONFIG = "${THISDIR}/files/checkout-config.json"

def swift_checkout_note(d, message):
    import bb.msg
    if bb.msg.loggerDefaultLogLevel <= bb.msg.BBLogFormatter.VERBOSE:
        bb.note(f"{d.getVar('PN')}: {message}")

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
    giturl = f"git://{rest};protocol=https;nobranch=1;name=swift-mirror"
    return bb.fetch2.FetchData(giturl, data).localpath

def swift_env_insteadof(env, count, url, d):
    env[f"GIT_CONFIG_KEY_{count}"] = f"url.{swift_mirror_path(url, d)}.insteadOf"
    env[f"GIT_CONFIG_VALUE_{count}"] = url
    return count + 1

def swift_url(d):
    from bb.fetch2 import URI
    for each_entry in (d.getVar("SRC_URI") or "").split():
        uri = URI(each_entry)
        if uri.scheme == "git" and uri.params.get("name") == "swift":
            return f"https://{uri.hostname}{uri.path}"
    bb.fatal("no git entry named swift in SRC_URI")

SWIFT_MIRROR = "${@swift_mirror_path(swift_url(d), d)}"

def swift_https_url(url):
    if "://" in url:
        scheme, rest = url.split("://", 1)
        return f"{scheme}://{rest.split('@', 1)[-1]}"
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
    if d.getVar("SWIFT_USE_GITHUB_TOKEN") == "1":
        env["GIT_CONFIG_GLOBAL"] = "/dev/null"
        env["GIT_CONFIG_COUNT"] = "1"
        env["GIT_CONFIG_KEY_0"] = "http.https://github.com/.extraheader"
        env["GIT_CONFIG_VALUE_0"] = f"AUTHORIZATION: basic {base64.b64encode(('x-access-token:' + os.environ.get('GITHUB_TOKEN', '')).encode()).decode()}"
    else:
        clone_flag = "--clone-with-ssh"
        if os.environ.get("SSH_KEY_FILE_PATH"):
            env["GIT_SSH_COMMAND"] = "ssh -i %s -o IdentitiesOnly=yes -o StrictHostKeyChecking=accept-new" % os.environ["SSH_KEY_FILE_PATH"]
    return env, clone_flag

def swift_remote_url(url, d):
    if d.getVar("SWIFT_USE_GITHUB_TOKEN") != "1" and url.startswith("https://github.com/"):
        return "git@github.com:" + url[len("https://github.com/"):]
    return url
def swift_repo_origin(repo):
    import subprocess
    return subprocess.check_output(["git", "-C", repo, "remote", "get-url", "origin"]).decode().strip()

def swift_dependency_repos(directory):
    for each_key in sorted(os.listdir(directory)):
        repo = os.path.join(directory, each_key)
        if each_key != "swift" and os.path.isdir(os.path.join(repo, ".git")):
            yield repo

def swift_submodules(repo):
    import subprocess
    gitmodules = os.path.join(repo, ".gitmodules")
    if not os.path.isfile(gitmodules):
        return []
    listing = subprocess.check_output(["git", "-C", repo, "config", "--file", ".gitmodules", "--list"]).decode().splitlines()
    submodules = {}
    for each_line in listing:
        key, _, value = each_line.partition("=")
        parts = key.split(".")
        if len(parts) == 3 and parts[0] == "submodule" and parts[2] in ("path", "url"):
            submodules.setdefault(parts[1], {})[parts[2]] = value
    return [(each_info["path"], each_info["url"])
            for each_info in submodules.values()
            if "path" in each_info and "url" in each_info]

def swift_mirror_update(source, mirror_path, env):
    import os
    import bb.process
    if not os.path.isdir(mirror_path):
        bb.process.run(["git", "clone", "--mirror", source, mirror_path], env=env)
        return
    bb.process.run(["git", "--git-dir", mirror_path, "fetch", source,
                    "+refs/heads/*:refs/heads/*",
                    "+refs/tags/*:refs/tags/*",
                    "+refs/remotes/origin/*:refs/remotes/origin/*"], env=env)

def swift_repo_mirrors(repo, d):
    yield swift_mirror_path(swift_repo_origin(repo), d)
    for each_path, each_url in swift_submodules(repo):
        yield swift_mirror_path(each_url, d)

def swift_dependency_repos_cleanup(directory, env):
    import bb
    bb.process.run(f"find {directory} -path '*/.git/*' -name '*.lock' -delete", shell=True, env=env)
    for each_repo in swift_dependency_repos(directory):
        bb.process.run(["git", "-C", each_repo, "reset", "--hard", "HEAD"], env=env)
        bb.process.run(["git", "-C", each_repo, "clean", "-fdx"], env=env)

def swift_checkout_lock(d):
    import os
    import bb.utils
    return bb.utils.lockfile(os.path.join(d.getVar("DL_DIR"), "swift-checkout.lock"))

def swift_progress_bounds(weights):
    total = sum(weights)
    bounds = []
    offset = 0.0
    for each_weight in weights:
        each_end = offset + 100.0 * each_weight / total
        bounds.append((offset, each_end))
        offset = each_end
    return bounds

def swift_fetch_progress_weights():
    # swift mirror fetch, update-checkout clone, update-checkout update, mirror loop
    return [5, 10, 1, 3]

def swift_unpack_progress_weights():
    # update-checkout clone, update-checkout update
    return [10, 1]

def swift_rescale_fetch_progress(event, d):
    import bb.build
    if isinstance(event, bb.build.TaskProgress) and event.progress >= 0 and d.getVar("_swift_checkout_active") != "1":
        start, end = swift_progress_bounds(swift_fetch_progress_weights())[0]
        event.progress = start + (end - start) * event.progress / 100

def swift_checkout_progress_handler(d, clone, update):
    import re
    import bb.progress
    class Handler(bb.progress.LineFilterProgressHandler):
        def __init__(self):
            self.lines = []
            self._clone = re.compile(r"Cloning \[(\d+)/(\d+)\]")
            self._update = re.compile(r"Updating \[(\d+)/(\d+)\]")
            self._updating = False
            super().__init__(d)
        def writeline(self, line):
            line = line.rstrip()
            self.lines.append(line)
            m = self._clone.search(line)
            if m:
                self.update(clone[0] + (clone[1] - clone[0]) * int(m.group(1)) / int(m.group(2)))
            m = self._update.search(line)
            if m:
                if not self._updating:
                    self._updating = True
                    self.update(update[0])
                self.update(update[0] + (update[1] - update[0]) * int(m.group(1)) / int(m.group(2)))
            return False
    return Handler()

do_cleanall[postfuncs] += "swift_cleanall_checkout"
python swift_cleanall_checkout() {
    import os, shutil
    project = d.getVar("SWIFT_DEPENDENCY_REPOS_DIR")
    if not os.path.isdir(project):
        return
    for each_repo in swift_dependency_repos(project):
        for each_mirror in swift_repo_mirrors(each_repo, d):
            shutil.rmtree(each_mirror, ignore_errors=True)
    shutil.rmtree(project, ignore_errors=True)
}

do_fetch[prefuncs] += "swift_fetch_prepare"
python swift_fetch_prepare() {
    import bb.event
    bb.event.register("swift_rescale_fetch_progress", swift_rescale_fetch_progress, data=d)
}

do_fetch[postfuncs] += "swift_fetch_checkout"
python swift_fetch_checkout() {
    import os, subprocess
    import bb
    import bb.process
    import bb.progress

    lf = swift_checkout_lock(d)
    try:
        d.setVar("_swift_checkout_active", "1")
        swift_checkout_note(d, "swift_fetch_checkout: start")
        project = d.getVar("SWIFT_DEPENDENCY_REPOS_DIR")
        bb.utils.mkdirhier(project)

        env, clone_flag = swift_git_env(d)

        swift = os.path.join(project, "swift")
        if not os.path.isdir(os.path.join(swift, ".git")):
            swift_checkout_note(d, f"swift_fetch_checkout: cloning swift into {swift}")
            bb.process.run(["git", "clone", "-s", "-n", d.getVar("SWIFT_MIRROR"), swift], env=env)
        pin = swift_checkout_pin(d)
        sha = subprocess.check_output(["git", "--git-dir", d.getVar("SWIFT_MIRROR"), "rev-parse", pin + "^{commit}"], env=env).decode().strip()
        swift_checkout_note(d, f"swift_fetch_checkout: checking out swift at {pin} ({sha})")
        bb.process.run(["git", "-C", swift, "checkout", "--detach", sha], env=env)

        # cleanup in case command was aborted
        swift_dependency_repos_cleanup(project, env)

        bounds = swift_progress_bounds(swift_fetch_progress_weights())
        clone, update, mirror = bounds[1], bounds[2], bounds[3]

        command = swift_checkout_command(d, clone_flag)
        swift_checkout_note(d, f"swift_fetch_checkout: running {' '.join(command)}, at: {swift}")
        handler = swift_checkout_progress_handler(d, clone, update)
        try:
            bb.process.run(command, cwd=swift, env=env, stderr=subprocess.STDOUT, log=handler)
        except bb.process.ExecutionError:
            for each_line in handler.lines:
                bb.error(f"{d.getVar('PN')}: {each_line}")
            raise
        for each_line in handler.lines:
            swift_checkout_note(d, each_line)

        dependencies = list(swift_dependency_repos(project))
        total = len(dependencies)
        progress = bb.progress.ProgressHandler(d)
        for index, each_dependency in enumerate(dependencies, 1):
            mirror_path = swift_mirror_path(swift_repo_origin(each_dependency), d)
            swift_checkout_note(d, f"swift_fetch_checkout: mirroring from {each_dependency} to {mirror_path}")
            bb.process.run(["git", "-C", each_dependency, "branch", "-f", "oe-checkout", "HEAD"], env=env)
            swift_mirror_update(each_dependency, mirror_path, env)
            refs = subprocess.check_output(["git", "--git-dir", mirror_path, "for-each-ref",
                                            "--format=%(refname)", "refs/remotes/origin/"], env=env).decode().split()
            for each_ref in refs:
                branch = each_ref.split("/", 3)[-1]
                if branch != "HEAD":
                    bb.process.run(["git", "--git-dir", mirror_path, "update-ref", f"refs/heads/{branch}", each_ref], env=env)
            progress.update(mirror[0] + (mirror[1] - mirror[0]) * index / total)

        for each_dependency in dependencies:
            submodules = swift_submodules(each_dependency)
            if not submodules:
                continue
            bb.process.run(["git", "-C", each_dependency, "submodule", "update", "--init", "--recursive"], env=env)
            for each_path, each_url in submodules:
                submodule_path = os.path.join(each_dependency, each_path)
                mirror_path = swift_mirror_path(each_url, d)
                swift_checkout_note(d, f"swift_fetch_checkout: mirroring submodule {each_url} to {mirror_path}")
                swift_mirror_update(submodule_path, mirror_path, env)
        swift_checkout_note(d, "swift_fetch_checkout: done")
    finally:
        bb.utils.unlockfile(lf)
}

do_unpack[postfuncs] += "swift_unpack_checkout"
python swift_unpack_checkout() {
    import os, subprocess
    import bb.process

    lf = swift_checkout_lock(d)
    try:
        swift_checkout_note(d, "swift_unpack_checkout: start")
        subprocess.run(["git", "-C", d.getVar("S"), "remote", "set-url", "origin", f"file://{d.getVar('SWIFT_MIRROR')}"], check=True)

        urls = [swift_https_url(swift_repo_origin(repo))
                for repo in swift_dependency_repos(d.getVar("SWIFT_DEPENDENCY_REPOS_DIR"))]

        env = dict(os.environ)
        env["GIT_CONFIG_GLOBAL"] = "/dev/null"
        count = 0
        for each_url in urls:
            count = swift_env_insteadof(env, count, each_url, d)
        for each_repo in swift_dependency_repos(d.getVar("SWIFT_DEPENDENCY_REPOS_DIR")):
            for each_path, each_url in swift_submodules(each_repo):
                count = swift_env_insteadof(env, count, each_url, d)
        env[f"GIT_CONFIG_KEY_{count}"] = "protocol.file.allow"
        env[f"GIT_CONFIG_VALUE_{count}"] = "always"
        count += 1
        env["GIT_CONFIG_COUNT"] = str(count)

        bounds = swift_progress_bounds(swift_unpack_progress_weights())
        command = swift_checkout_command(d)
        swift_checkout_note(d, f"swift_unpack_checkout: running {' '.join(command)}, at: {d.getVar('S')}")
        handler = swift_checkout_progress_handler(d, bounds[0], bounds[1])
        try:
            bb.process.run(command, cwd=d.getVar("S"), env=env, stderr=subprocess.STDOUT, log=handler)
        except bb.process.ExecutionError:
            for each_line in handler.lines:
                bb.error(f"{d.getVar('PN')}: {each_line}")
            raise
        for each_line in handler.lines:
            swift_checkout_note(d, each_line)

        for each_repo, each_url in zip(swift_dependency_repos(d.getVar("UNPACKDIR")), urls):
            subprocess.run(["git", "-C", each_repo, "remote", "set-url", "origin", swift_remote_url(each_url, d)], check=True)
        subprocess.run(["git", "-C", d.getVar("S"), "remote", "set-url", "origin", swift_remote_url(swift_url(d), d)], check=True)
        swift_checkout_note(d, "swift_unpack_checkout: done")
    finally:
        bb.utils.unlockfile(lf)
}
