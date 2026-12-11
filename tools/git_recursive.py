"""Work with the collector and every checked-out Git submodule."""
from argparse import ArgumentParser
from dataclasses import dataclass, field
import os
from pathlib import Path
import shutil
import subprocess
import sys

from git_publish import MODULES, config, guard_worktree, head, read, write


BASE = Path(__file__).resolve().parents[1]
HEADS = "refs/heads/"


@dataclass
class Repo:
    path: Path
    name: str
    revision: str
    branch: str
    pin: str
    children: dict[str, "Repo"] = field(default_factory=dict)


def gitlinks(path, revision=None):
    if revision:
        entries = read(path, "ls-tree", "-r", "-z", revision)
    else:
        entries = read(path, "ls-files", "--stage", "-z")
    links = {}
    for entry in entries.split("\0"):
        if not entry.startswith("160000 "):
            continue
        metadata, name = entry.split("\t", 1)
        fields = metadata.split()
        if revision is None and fields[2] != "0":
            raise RuntimeError(f"{path}: resolve the unmerged submodule entry {name!r} first")
        links[name] = fields[2] if revision else fields[1]
    return links


def discover(path, pin=""):
    top = read(path, "rev-parse", "--show-toplevel", optional=True) if path.is_dir() else ""
    if not top or path != Path(top).resolve() or path != path.resolve():
        raise RuntimeError(f"{path}: expected an initialized Git worktree. Run git submodule update --init --recursive.")
    revision = head(path)
    if not revision:
        raise RuntimeError(f"{path}: create its first commit before running the wrapper")
    branch = read(path, "symbolic-ref", "-q", "HEAD", optional=True).removeprefix(HEADS)
    name = path.relative_to(BASE).as_posix() if pin else BASE.name
    repo = Repo(path, name, revision, branch, pin)
    repo.children = {name: discover(path / name, digest) for name, digest in gitlinks(path).items()}
    return repo


def bottom_up(repo):
    for child in repo.children.values():
        yield from bottom_up(child)
    yield repo


def validate(repos):
    for repo in repos:
        guard_worktree(repo.path)
        if not repo.branch and (not repo.pin or repo.revision != repo.pin):
            raise RuntimeError(f"{repo.name}: switch to a branch to keep its detached HEAD at {repo.revision[:12]}")


def status(repo, *args):
    return read(repo.path, "status", "--porcelain=v1", "--ignore-submodules=dirty", *args)


def commit_all(repos, args):
    pending = set()
    for repo in repos:
        changes = status(repo, "--untracked-files=normal" if args.include_untracked else "--untracked-files=no")
        if changes or any(child.path in pending for child in repo.children.values()):
            if not repo.branch:
                raise RuntimeError(f"{repo.name}: switch to a branch before committing changes")
            if not args.dry_run:
                read(repo.path, "var", "GIT_AUTHOR_IDENT")
                read(repo.path, "var", "GIT_COMMITTER_IDENT")
            pending.add(repo.path)

    completed = []
    try:
        for repo in repos:
            if repo.path not in pending:
                continue
            if args.dry_run:
                print(f"Would commit {repo.name}")
                continue
            write(repo.path, "add", "-A" if args.include_untracked else "-u", "--", ".")
            if read(repo.path, "diff", "--cached", "--name-only", "--ignore-submodules=none"):
                write(repo.path, "commit", "-m", args.message)
                completed.append(repo.name)
    except RuntimeError as error:
        raise partial("Committed", completed, error) from None
    if not pending or (not args.dry_run and not completed):
        print("No changes to commit.")


def pull_target(repo):
    branch = repo.branch
    upstream = config(repo.path, f"branch.{branch}.remote") or "origin"
    ref = config(repo.path, f"branch.{branch}.merge") or HEADS + branch
    return upstream, ref


def check_target(repo, remote, ref, push=False):
    if remote != ".":
        args = ("--push",) if push else ()
        if not read(repo.path, "remote", "get-url", *args, "--", remote, optional=True):
            raise RuntimeError(f"{repo.name}: configure remote {remote!r}")
    if not ref.startswith(HEADS):
        raise RuntimeError(f"{repo.name}: expected a branch ref, received {ref!r}")
    read(repo.path, "check-ref-format", ref)


def push_all(repos, args):
    plan = []
    for repo in repos:
        if not repo.branch:
            print(f"{repo.name}: detached at its pin, skipping branch push")
            continue
        upstream, ref = pull_target(repo)
        remote = (config(repo.path, f"branch.{repo.branch}.pushRemote")
                  or config(repo.path, "remote.pushDefault") or upstream)
        if remote != upstream:
            ref = HEADS + repo.branch
        check_target(repo, remote, ref, push=True)
        if remote == ".":
            raise RuntimeError(f"{repo.name}: configure a push remote outside this repository")
        plan.append((repo, remote, ref))

    completed = []
    try:
        for repo, remote, ref in plan:
            print(f"{'Would push' if args.dry_run else 'Pushing'} {repo.name} to {remote}:{ref[len(HEADS):]}", flush=True)
            if args.dry_run:
                continue
            write(repo.path, "push", "--no-follow-tags", "--recurse-submodules=check",
                  "--", remote, f"{repo.revision}:{ref}")
            completed.append(repo.name)
    except RuntimeError as error:
        raise partial("Pushed", completed, error) from None


def baseline_push_url(repo):
    urls = read(repo.path, "remote", "get-url", "--push", "--all", "origin").splitlines()
    if len(urls) != 1:
        raise RuntimeError(f"{repo.name}: configure exactly one origin push URL")
    return urls[0]


def publish_baseline(root, repos, apply):
    if set(root.children) != set(MODULES) or len(repos) != len(MODULES) + 1:
        raise RuntimeError("The baseline requires the collector and all five Apex submodules")
    ref = HEADS + "main"
    for repo in repos:
        if repo.branch != "main" or status(repo, "--untracked-files=normal"):
            raise RuntimeError(f"{repo.name}: use a clean main branch to publish the baseline")
        if repo.pin and repo.pin != repo.revision:
            raise RuntimeError(f"{repo.name}: commit its current submodule pin in the collector first")
    plan = []
    for repo in repos:
        url = baseline_push_url(repo)
        remote_ref = read(repo.path, "ls-remote", "--refs", "--heads", "--", url, ref)
        previous = remote_ref.split()[0] if remote_ref else ""
        print(f"{repo.name} origin/main  {previous[:12] or 'new branch'} -> {repo.revision[:12]}", flush=True)
        lease = f"--force-with-lease={ref}:{previous}"
        plan.append((repo, url, (lease, "--", "origin", f"{repo.revision}:{ref}")))

    common = ("push", "--no-follow-tags", "--recurse-submodules=no")
    for repo, url, args in plan:
        if baseline_push_url(repo) != url:
            raise RuntimeError(f"{repo.name}: origin changed during the publish check")
        write(repo.path, *common, "--dry-run", "--no-verify", *args)
    if not apply:
        print("Publish check passed. Run publish-baseline --apply to update the six main branches.")
        return

    completed = []
    try:
        for repo, url, args in plan:
            if baseline_push_url(repo) != url or head(repo.path) != repo.revision:
                raise RuntimeError(f"{repo.name}: checkout or destination changed during publishing")
            write(repo.path, *common, *args)
            completed.append(repo.name)
    except RuntimeError as error:
        raise partial("Published", completed, error) from None


def ancestor(repo, before, after):
    result = subprocess.run(["git", "-C", str(repo.path), "merge-base", "--is-ancestor", before, after],
                            capture_output=True)
    if result.returncode not in (0, 1):
        raise RuntimeError(os.fsdecode(result.stderr).strip())
    return result.returncode == 0


def contains(repo, tip, revision):
    return bool(read(repo.path, "rev-parse", "--verify", f"{revision}^{{commit}}", optional=True)
                and ancestor(repo, revision, tip))


def fetch_tip(repo, remote, ref):
    write(repo.path, "fetch", "--no-recurse-submodules", "--no-tags", "--", remote, ref)
    return read(repo.path, "rev-parse", "--verify", "FETCH_HEAD^{commit}")


def plan_pull(repo, parent_pin, upstreams, plan):
    target = parent_pin
    if repo.branch:
        remote, ref = upstreams[repo.path]
        fetched = fetch_tip(repo, remote, ref)
        if ancestor(repo, repo.revision, fetched):
            target = fetched
        elif ancestor(repo, fetched, repo.revision):
            target = repo.revision
        else:
            raise RuntimeError(f"{repo.name}: {repo.branch} diverged from {remote}:{ref[len(HEADS):]}")
        if parent_pin and not contains(repo, target, parent_pin):
            raise RuntimeError(f"{repo.name}: {repo.branch} does not contain its parent's pin {parent_pin[:12]}")
    elif target != repo.revision:
        if not read(repo.path, "rev-parse", "--verify", f"{target}^{{commit}}", optional=True):
            fetch_tip(repo, "origin", target)

    children = gitlinks(repo.path, target)
    added = [name for name in children if name not in repo.children]
    plan.append((repo, target, added))
    for name, pin in children.items():
        if name in repo.children:
            plan_pull(repo.children[name], pin, upstreams, plan)


def pull_all(root, repos, args):
    upstreams = {}
    for repo in repos:
        if read(repo.path, "diff", "--cached", "--name-only", "--ignore-submodules=none") or read(
                repo.path, "diff", "--name-only", "--ignore-submodules=all"):
            raise RuntimeError(f"{repo.name}: commit or stash tracked changes before pulling")
        if repo.branch:
            remote, ref = pull_target(repo)
            check_target(repo, remote, ref)
            upstreams[repo.path] = (remote, ref)
            if args.dry_run:
                print(f"Would pull {repo.name} from {remote}:{ref[len(HEADS):]}")
        elif args.dry_run:
            print(f"Would update {repo.name} to the parent pin")
    if args.dry_run:
        return

    # Fetch and verify all existing branches before changing any checkout.
    plan = []
    plan_pull(root, "", upstreams, plan)
    completed = []
    try:
        for repo, target, added in plan:
            if target != repo.revision:
                if repo.branch:
                    write(repo.path, "-c", "submodule.recurse=false", "merge", "--ff-only", "--no-edit", target)
                else:
                    write(repo.path, "switch", "--no-recurse-submodules", "--detach", target)
                completed.append(repo.name)
            if added:
                write(repo.path, "submodule", "update", "--init", "--recursive", "--", *added)
        for repo, _, _ in plan:
            for name in gitlinks(repo.path, head(repo.path)):
                if read(repo.path, "diff", "--name-only", "--ignore-submodules=dirty", "--", name):
                    print(f"{repo.name}/{name}: checkout differs from the recorded pin. Commit to record the new pin.")
    except RuntimeError as error:
        raise partial("Updated", completed, error) from None


def partial(verb, repos, error):
    if repos:
        print(f"{verb} before failure: {', '.join(repos)}", file=sys.stderr)
    return error


def cola_all(repos, args):
    if not args.dry_run:
        executable = shutil.which(args.executable or "git-cola")
        command = [executable] if executable else ["git", "cola"]
        if args.executable and not executable:
            raise RuntimeError(f"Git Cola executable not found: {args.executable}")
        if not executable and not read(BASE, "cola", "--version", optional=True):
            raise RuntimeError("Install Git Cola and put git-cola on PATH, or pass --executable PATH")
    for repo in reversed(repos):
        print(f"{'Would open' if args.dry_run else 'Opening'} Git Cola for {repo.name}", flush=True)
        if not args.dry_run:
            subprocess.Popen([*command, "--repo", str(repo.path)], cwd=repo.path)


def main():
    parser = ArgumentParser(description=__doc__)
    subcommands = parser.add_subparsers(dest="command", required=True)
    commit = subcommands.add_parser("commit", help="commit changes and child pins from the leaves to the collector")
    commit.add_argument("-m", "--message", required=True)
    commit.add_argument("--include-untracked", action="store_true", help="stage unignored new files too")
    push = subcommands.add_parser("push", help="push commits from the leaves to the collector")
    publish = subcommands.add_parser("publish-baseline", help="check or replace the six origin main branches")
    publish.add_argument("--apply", action="store_true", help="force-push main after checking each remote branch")
    pull = subcommands.add_parser("pull", help="fast-forward branches and update detached submodule pins")
    cola = subcommands.add_parser("cola", help="open one Git Cola window per repository")
    cola.add_argument("--executable", help="Git Cola executable name or path")
    for command in (commit, push, pull, cola):
        command.add_argument("--dry-run", action="store_true", help="preview operations without writing or contacting remotes")
    args = parser.parse_args()
    if args.command == "commit" and not args.message.strip():
        parser.error("Pass a nonempty commit message.")

    try:
        root = discover(BASE)
        repos = list(bottom_up(root))
        if args.command == "cola":
            cola_all(repos, args)
        else:
            validate(repos)
            if args.command == "commit":
                commit_all(repos, args)
            elif args.command == "push":
                push_all(repos, args)
            elif args.command == "publish-baseline":
                publish_baseline(root, repos, args.apply)
            else:
                pull_all(root, repos, args)
    except (OSError, RuntimeError) as error:
        parser.exit(1, f"Apex Git: {error}\n")


if __name__ == "__main__":
    main()
