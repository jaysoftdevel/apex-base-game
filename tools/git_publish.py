"""Commit and push the Apex component repositories."""
from argparse import ArgumentParser
from dataclasses import dataclass
import os
from pathlib import Path
import subprocess
import sys


MODULES = ("game-engine", "apex-world", "apex-car-models", "game-assets", "car-assets")
BASE = Path(__file__).resolve().parents[1]
READ_ENV = dict(os.environ, GIT_OPTIONAL_LOCKS="0")


def read(repo, *args, optional=False):
    result = subprocess.run(
        ["git", "-C", str(repo), *args], env=READ_ENV, capture_output=True
    )
    if result.returncode:
        if optional:
            return ""
        message = os.fsdecode(result.stderr).strip()
        raise RuntimeError(f"{repo.name}: {message or 'git ' + args[0] + ' failed'}")
    return os.fsdecode(result.stdout).rstrip("\r\n")


def write(repo, *args):
    result = subprocess.run(["git", "-C", str(repo), *args])
    if result.returncode:
        raise RuntimeError(f"{repo.name}: git {args[0]} failed (exit {result.returncode})")


def repository(path):
    if not path.is_dir() or path.resolve().parent != path.parent.resolve() or path.is_symlink():
        raise RuntimeError(f"{path.name}: expected a checked-out repository at {path}")
    if not has_own_repo(path):
        raise RuntimeError(f"{path.name}: initialize the submodule or check out its own Git repository")
    return path


def has_own_repo(path):
    if not path.is_dir():
        return False
    top = read(path, "rev-parse", "--show-toplevel", optional=True)
    return bool(top and Path(top).resolve() == path.resolve())


def guard_worktree(repo):
    for operation in ("MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD", "rebase-merge", "rebase-apply", "sequencer"):
        path = Path(read(repo, "rev-parse", "--git-path", operation))
        if (repo / path).exists():
            raise RuntimeError(f"{repo.name}: finish the Git operation first ({operation})")
    if read(repo, "ls-files", "-u"):
        raise RuntimeError(f"{repo.name}: resolve the unmerged index entries first")


def config(repo, key):
    return read(repo, "config", "--get", key, optional=True)


def submodule_branch(repo):
    # Git submodule update commonly leaves HEAD detached. Use the branch the
    # collector declares for this exact path, or the checked-out remote default.
    modules_file = BASE / ".gitmodules"
    if modules_file.is_file() and has_own_repo(BASE):
        for row in read(BASE, "config", "-z", "-f", str(modules_file), "--get-regexp",
                        r"^submodule\..*\.path$", optional=True).split("\0"):
            key, _, path = row.partition("\n")
            if path != repo.name:
                continue
            branch = read(BASE, "config", "-f", str(modules_file), "--get",
                          key.removesuffix(".path") + ".branch", optional=True)
            if branch == ".":
                branch = read(BASE, "symbolic-ref", "--quiet", "--short", "HEAD", optional=True)
                if not branch:
                    raise RuntimeError("apex-game-base: switch to a branch for submodules configured with branch = .")
            if branch:
                return branch
    remote = config(repo, "remote.pushDefault") or "origin"
    default = read(repo, "symbolic-ref", "--quiet", f"refs/remotes/{remote}/HEAD", optional=True)
    if default:
        return default.removeprefix(f"refs/remotes/{remote}/")
    raise RuntimeError(f"{repo.name}: HEAD is detached and no target branch is configured. "
                       f"Switch to a branch, or set one for this path in .gitmodules.")


@dataclass(frozen=True)
class Plan:
    repo: Path
    remote: str
    target: str
    changes: bool
    ignored_untracked: bool
    set_upstream: bool = False

    def push(self):
        args = ["push", "--no-follow-tags", "--recurse-submodules=no"]
        if self.set_upstream:
            args.append("--set-upstream")
        write(self.repo, *args, "--", self.remote, "HEAD:" + self.target)


def prepare(repo, include_untracked=False, collector=False):
    guard_worktree(repo)
    attached = read(repo, "symbolic-ref", "--quiet", "--short", "HEAD", optional=True)
    if collector and not attached:
        raise RuntimeError("apex-game-base: switch to a branch before using --push-base")
    branch = attached or submodule_branch(repo)
    upstream = config(repo, f"branch.{branch}.remote")
    remote = config(repo, f"branch.{branch}.pushRemote") or config(repo, "remote.pushDefault") or upstream or "origin"
    if remote == "." or not read(repo, "remote", "get-url", "--push", "--", remote, optional=True):
        raise RuntimeError(f"{repo.name}: configure a Git push remote named {remote!r}")
    tracked_ref = config(repo, f"branch.{branch}.merge")
    target = tracked_ref if upstream == remote and tracked_ref else f"refs/heads/{branch}"
    if not target.startswith("refs/heads/"):
        raise RuntimeError(f"{repo.name}: expected a branch for the push destination")
    read(repo, "check-ref-format", target)
    tracked = bool(read(repo, "status", "--porcelain=v1", "--untracked-files=no", "--ignore-submodules=none"))
    untracked = bool(read(repo, "ls-files", "--others", "--exclude-standard"))
    changes = tracked or (untracked and include_untracked)
    if not collector and not changes and not head(repo):
        raise RuntimeError(f"{repo.name}: create an initial commit or include untracked source files")
    return Plan(repo, remote, target, changes, untracked and not include_untracked,
                set_upstream=bool(attached and not upstream))


def head(repo):
    return read(repo, "rev-parse", "--verify", "HEAD", optional=True)


def collector_paths():
    if not has_own_repo(BASE):
        raise RuntimeError("apex-game-base: initialize the collector's Git repository before using --push-base")
    entries = read(BASE, "ls-files", "--stage", "--", *MODULES).splitlines()
    paths = [line.partition("\t")[2] for line in entries if line.startswith("160000 ") and
             line.partition("\t")[0].endswith(" 0")]
    if len(paths) != len(MODULES) or set(paths) != set(MODULES):
        raise RuntimeError("apex-game-base: --push-base requires all five paths to be registered Git submodules")
    return paths


def changed_links(paths):
    if not head(BASE):
        return list(paths)
    entries = read(BASE, "ls-tree", "HEAD", "--", *paths).splitlines()
    pins = {}
    for entry in entries:
        meta, _, path = entry.partition("\t")
        mode, _, object_id = meta.split(" ")
        if mode == "160000":
            pins[path] = object_id
    return [path for path in paths if pins.get(path) != head(BASE / path)]


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("component", choices=("all", *MODULES))
    parser.add_argument("message", nargs="?", help="commit message for new changes")
    parser.add_argument("--include-untracked", action="store_true", help="stage new files that Git does not ignore")
    parser.add_argument("--dry-run", action="store_true", help="preview the local plan without changing Git or contacting remotes")
    parser.add_argument("--push-base", action="store_true", help="also record and push the collector's five Git submodule pointers")
    options = parser.parse_intermixed_args()
    if options.push_base and options.component != "all":
        parser.error("--push-base is available in git-push-all")
    names = MODULES if options.component == "all" else (options.component,)
    plans = [prepare(repository(BASE / name), options.include_untracked) for name in names]
    links = collector_paths() if options.push_base else []
    parent = prepare(BASE, collector=True) if links else None
    changed = any(plan.changes for plan in plans)
    if not options.dry_run and (changed or (links and changed_links(links))):
        if not (options.message and options.message.strip()):
            parser.error("Pass a commit message when there are changes to commit.")

    verb = "Would push" if options.dry_run else "Push plan"
    for plan in plans:
        action = "commit and push" if plan.changes else "push existing commits"
        print(f"{verb} {plan.repo.name} to {plan.remote}:{plan.target.removeprefix('refs/heads/')} ({action})", flush=True)
        if plan.ignored_untracked:
            print(f"{plan.repo.name}: untracked files are outside this commit. Stage them or use --include-untracked.", flush=True)
    if parent:
        print(f"{verb} apex-game-base submodule pointers to {parent.remote}:{parent.target.removeprefix('refs/heads/')}", flush=True)
    if options.dry_run:
        return

    pushed = []
    try:
        for plan in plans:
            if plan.changes:
                write(plan.repo, "add", "-A" if options.include_untracked else "-u", "--", ".")
                # A staged deletion or a file edited after preflight may leave no patch.
                if read(plan.repo, "diff", "--cached", "--name-only", "--ignore-submodules=dirty"):
                    write(plan.repo, "commit", "-m", options.message)
            plan.push()
            pushed.append(plan.repo.name)
        if parent:
            pending = changed_links(links)
            if pending:
                write(BASE, "commit", "--only", "-m", options.message, "--", *pending)
            parent.push()
            pushed.append(BASE.name)
    except RuntimeError as error:
        if pushed:
            print("Already pushed: " + ", ".join(pushed), file=sys.stderr)
        raise error from None

    print("Pushed " + ", ".join(pushed))


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        sys.exit(f"Apex Git: {error}")
