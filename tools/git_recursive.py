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


def discover(path, pin="", *, allow_missing=False):
    top = read(path, "rev-parse", "--show-toplevel", optional=True) if path.is_dir() else ""
    if not top or path != Path(top).resolve() or path != path.resolve():
        raise RuntimeError(f"{path}: expected an initialized Git worktree. Run git submodule update --init --recursive.")
    revision = head(path)
    if not revision:
        raise RuntimeError(f"{path}: create its first commit before running the wrapper")
    branch = read(path, "symbolic-ref", "-q", "HEAD", optional=True).removeprefix(HEADS)
    name = path.relative_to(BASE).as_posix() if pin else BASE.name
    repo = Repo(path, name, revision, branch, pin)
    for name, digest in gitlinks(path).items():
        child = path / name
        if allow_missing and child == child.resolve() and (
                not child.exists() or (child.is_dir() and not any(child.iterdir()))):
            continue
        repo.children[name] = discover(child, digest, allow_missing=allow_missing)
    return repo


def bottom_up(repo):
    for child in repo.children.values():
        yield from bottom_up(child)
    yield repo


def status(repo, *args):
    return read(repo.path, "status", "--porcelain=v1", "--ignore-submodules=dirty", *args)


def working_branch(repo):
    base = f"apex-work/{repo.revision[:12]}"
    branch = base
    suffix = 1
    while read(repo.path, "show-ref", "--verify", f"{HEADS}{branch}", optional=True):
        suffix += 1
        branch = f"{base}-{suffix}"
    return branch


def commit_all(repos, args):
    pending = set()
    for repo in repos:
        changes = status(repo, "--untracked-files=normal" if args.include_untracked else "--untracked-files=no")
        if changes or any(child.path in pending for child in repo.children.values()):
            if not repo.branch and not repo.pin:
                raise RuntimeError(f"{repo.name}: use the collector's working branch before committing")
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
            if not repo.branch:
                branch = working_branch(repo)
                write(repo.path, "switch", "--no-recurse-submodules", "-c", branch)
                print(f"{repo.name}: saving changes on {branch}", flush=True)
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


@dataclass(frozen=True)
class Push:
    repo: Repo
    remote: str
    ref: str
    url: str

    def run(self, dry_run):
        if push_url(self.repo, self.remote) != self.url:
            raise RuntimeError(f"{self.repo.name}: {self.remote} changed after fetching")
        if dry_run:
            options = ("--dry-run", "--no-verify", "--recurse-submodules=no")
        else:
            options = ("--recurse-submodules=check",)
        write(self.repo.path, "push", "--no-follow-tags", *options,
              "--", self.remote, f"{self.repo.revision}:{self.ref}")


def push_target(repo, branch):
    if repo.pin:
        return "origin", HEADS + branch
    if not repo.branch:
        raise RuntimeError(f"{repo.name}: the collector needs a branch for push, or use push-submodules")
    upstream, ref = pull_target(repo)
    remote = (config(repo.path, f"branch.{repo.branch}.pushRemote")
              or config(repo.path, "remote.pushDefault") or upstream)
    return remote, ref if remote == upstream else HEADS + repo.branch


def push_url(repo, remote):
    urls = read(repo.path, "remote", "get-url", "--push", "--all", "--", remote).splitlines()
    if len(urls) != 1:
        raise RuntimeError(f"{repo.name}: configure exactly one {remote} push URL")
    return urls[0]


def remote_tip(repo, url, ref):
    refs = read(repo.path, "ls-remote", "--refs", "--heads", "--", url, ref)
    for row in refs.splitlines():
        digest, name = row.split("\t", 1)
        if name == ref:
            return digest
    return ""


def prepare_push(repo, branch):
    remote, ref = push_target(repo, branch)
    if remote == ".":
        raise RuntimeError(f"{repo.name}: configure a push remote outside this repository")
    check_target(repo, remote, ref, push=True)
    url = push_url(repo, remote)
    print(f"Fetching {repo.name} from {remote}", flush=True)
    write(repo.path, "fetch", "--no-recurse-submodules", "--", remote)
    tip = remote_tip(repo, url, ref)
    if tip:
        # A single-branch fetch or a separate push URL can omit the target ref.
        tip = fetch_tip(repo, url, ref)
        if not ancestor(repo, tip, repo.revision):
            if read(repo.path, "rev-parse", "--is-shallow-repository") == "true":
                raise RuntimeError(f"{repo.name}: shallow history cannot prove a fast-forward from {tip[:12]}")
            raise RuntimeError(f"{repo.name}: {remote}:{ref[len(HEADS):]} at {tip[:12]} is ahead of or diverged "
                               f"from HEAD {repo.revision[:12]}")
    print(f"  {remote}:{ref[len(HEADS):]}  {tip[:12] or 'new branch'} -> {repo.revision[:12]}", flush=True)
    if status(repo, "--untracked-files=normal"):
        print("  Uncommitted files stay local", flush=True)
    return Push(repo, remote, ref, url)


def push_all(repos, args):
    read(BASE, "check-ref-format", "--branch", args.branch)
    plan = []
    errors = []
    for repo in repos:
        try:
            plan.append(prepare_push(repo, args.branch))
        except RuntimeError as error:
            errors.append(str(error))
    if errors:
        raise RuntimeError("Preflight failed before any push\n" + "\n".join(errors))
    if not plan:
        raise RuntimeError("No repositories to push")
    for push in plan:
        push.run(dry_run=True)
    if args.dry_run:
        print(f"Fetch and push checks passed for {len(plan)} repositories")
        return

    completed = []
    try:
        for push in plan:
            print(f"Pushing {push.repo.name} to {push.remote}:{push.ref[len(HEADS):]}", flush=True)
            push.run(dry_run=False)
            if remote_tip(push.repo, push.url, push.ref) != push.repo.revision:
                raise RuntimeError(f"{push.repo.name}: remote tip changed after pushing")
            completed.append(push.repo.name)
            # Single-branch clones do not automatically record pushes to other
            # branches. Parent pushes need this verified remote-tracking ref.
            tracking = f"refs/remotes/{push.remote}/{push.ref[len(HEADS):]}"
            if read(push.repo.path, "rev-parse", "--verify", tracking, optional=True) != push.repo.revision:
                write(push.repo.path, "update-ref", "--no-deref", "-m", "git-all push",
                      tracking, push.repo.revision)
    except RuntimeError as error:
        raise partial("Verified", completed, error) from None
    print(f"Verified all {len(completed)} remote branch tips")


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
        url = push_url(repo, "origin")
        previous = remote_tip(repo, url, ref)
        print(f"{repo.name} origin/main  {previous[:12] or 'new branch'} -> {repo.revision[:12]}", flush=True)
        lease = f"--force-with-lease={ref}:{previous}"
        plan.append((repo, url, (lease, "--", "origin", f"{repo.revision}:{ref}")))

    common = ("push", "--no-follow-tags", "--recurse-submodules=no")
    for repo, url, args in plan:
        if push_url(repo, "origin") != url:
            raise RuntimeError(f"{repo.name}: origin changed during the publish check")
        write(repo.path, *common, "--dry-run", "--no-verify", *args)
    if not apply:
        print("Publish check passed. Run publish-baseline --apply to update the six main branches.")
        return

    completed = []
    try:
        for repo, url, args in plan:
            if push_url(repo, "origin") != url or head(repo.path) != repo.revision:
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


def fetch_tip(repo, remote, ref):
    write(repo.path, "fetch", "--no-recurse-submodules", "--no-tags", "--", remote, ref)
    return read(repo.path, "rev-parse", "--verify", "FETCH_HEAD^{commit}")


@dataclass(frozen=True)
class PullUpdate:
    repo: Repo
    target: str
    checkout_detached: bool
    added: list[str]


def plan_pull(repo, target, plan):
    remote = pull_target(repo)[0] if repo.branch else "origin"
    if repo.pin and remote != ".":
        print(f"Fetching {repo.name} from {remote}", flush=True)
        write(repo.path, "fetch", "--no-recurse-submodules", "--", remote)

    checkout_detached = not repo.branch
    if target != repo.revision:
        if not read(repo.path, "rev-parse", "--verify", f"{target}^{{commit}}", optional=True):
            fetch_tip(repo, remote if remote != "." else "origin", target)
        advances = ancestor(repo, repo.revision, target)
        if not repo.branch and repo.revision != repo.pin and not advances:
            raise RuntimeError(f"{repo.name}: detached commit {repo.revision[:12]} is outside the incoming pin's "
                               "history. Switch to a new branch at that commit, then pull again.")
        # A local branch that cannot fast-forward to the pin stays at its current commit.
        checkout_detached = checkout_detached or not advances

    children = gitlinks(repo.path, target)
    added = [name for name in children if name not in repo.children]
    plan.append(PullUpdate(repo, target, checkout_detached, added))
    for name, pin in children.items():
        if name in repo.children:
            plan_pull(repo.children[name], pin, plan)


def pull_all(root, repos, args):
    if not root.branch:
        raise RuntimeError(f"{root.name}: check out a branch before pulling the collector")
    remote, ref = pull_target(root)
    check_target(root, remote, ref)
    for repo in repos:
        guard_worktree(repo.path)
        if gitlinks(repo.path) != gitlinks(repo.path, repo.revision):
            raise RuntimeError(f"{repo.name}: commit or unstage the staged submodule pins before pulling")
    if args.dry_run:
        print(f"Would pull {root.name} from {remote}:{ref[len(HEADS):]}")
        for repo in repos:
            if repo.pin:
                print(f"Would fetch {repo.name} and update it to its parent pin")
            for name in gitlinks(repo.path):
                if name not in repo.children:
                    print(f"Would initialize {repo.name}/{name}")
        return

    # Fetch and verify all existing branches before changing any checkout.
    print(f"Fetching {root.name} from {remote}", flush=True)
    fetched = fetch_tip(root, remote, ref)
    if ancestor(root, root.revision, fetched):
        target = fetched
    elif ancestor(root, fetched, root.revision):
        target = root.revision
    else:
        raise RuntimeError(f"{root.name}: {root.branch} diverged from {remote}:{ref[len(HEADS):]}")
    plan = []
    plan_pull(root, target, plan)
    for update in plan:
        repo = update.repo
        if update.target != repo.revision and (
                read(repo.path, "diff", "--cached", "--name-only", "--ignore-submodules=none") or read(
                    repo.path, "diff", "--name-only", "--ignore-submodules=all")):
            raise RuntimeError(f"{repo.name}: commit or stash tracked changes before updating to {update.target[:12]}")
    completed = []
    try:
        for update in plan:
            repo = update.repo
            if head(repo.path) != repo.revision or read(
                    repo.path, "symbolic-ref", "-q", "HEAD", optional=True).removeprefix(HEADS) != repo.branch:
                raise RuntimeError(f"{repo.name}: checkout changed while fetching")
            if update.target != repo.revision:
                if update.checkout_detached:
                    if repo.branch:
                        print(f"{repo.name}: leaving {repo.branch} at {repo.revision[:12]} and checking out the parent pin",
                              flush=True)
                    write(repo.path, "switch", "--no-recurse-submodules", "--no-overwrite-ignore",
                          "--detach", update.target)
                else:
                    write(repo.path, "-c", "submodule.recurse=false", "merge", "--ff-only", "--no-edit",
                          "--no-overwrite-ignore", update.target)
                completed.append(repo.name)
            if update.added:
                write(repo.path, "submodule", "update", "--init", "--recursive", "--checkout", "--", *update.added)
                completed.extend(f"{repo.name}/{name}" for name in update.added)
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
    push = subcommands.add_parser("push", help="fetch, push and verify the submodules and collector")
    push_submodules = subcommands.add_parser("push-submodules", help="fetch, push and verify only submodules")
    for command in (push, push_submodules):
        command.add_argument("--branch", default="man", help="submodule destination on origin (default: man)")
        command.add_argument("--dry-run", action="store_true", help="fetch and check all destinations without pushing")
    publish = subcommands.add_parser("publish-baseline", help="check or replace the six origin main branches")
    publish.add_argument("--apply", action="store_true", help="force-push main after checking each remote branch")
    pull = subcommands.add_parser("pull", help="fast-forward branches and update detached submodule pins")
    cola = subcommands.add_parser("cola", help="open one Git Cola window per repository")
    cola.add_argument("--executable", help="Git Cola executable name or path")
    for command in (commit, pull, cola):
        command.add_argument("--dry-run", action="store_true", help="preview operations without writing or contacting remotes")
    args = parser.parse_args()
    if args.command == "commit" and not args.message.strip():
        parser.error("Pass a nonempty commit message.")

    try:
        root = discover(BASE, allow_missing=args.command == "pull")
        repos = list(bottom_up(root))
        if args.command == "cola":
            cola_all(repos, args)
        elif args.command == "pull":
            pull_all(root, repos, args)
        else:
            for repo in repos:
                guard_worktree(repo.path)
            if args.command == "commit":
                commit_all(repos, args)
            elif args.command in ("push", "push-submodules"):
                push_all(repos if args.command == "push" else repos[:-1], args)
            elif args.command == "publish-baseline":
                publish_baseline(root, repos, args.apply)
    except (OSError, RuntimeError) as error:
        parser.exit(1, f"Apex Git: {error}\n")


if __name__ == "__main__":
    main()
