# Recursive Git and Git Cola

Run the collector's `git-all.sh` on Linux or `git-all.bat` on Windows. The commands discover the collector, its initialized submodules, and any submodules nested inside them. Use the same arguments on either platform.

| Action | Linux invocation |
|---|---|
| Commit tracked changes and submodule pins | `./git-all.sh commit -m "Describe changes"` |
| Commit including new files | `./git-all.sh commit -m "Describe changes" --include-untracked` |
| Push all branches | `./git-all.sh push` |
| Pull updates for all repositories | `./git-all.sh pull` |
| Open all repositories in Git Cola | `./git-all.sh cola` |

Add `--dry-run` after any action to preview it locally.

## Commit and push

The wrapper commits the deepest submodules first and records their new commit IDs in the parent commits. It includes all tracked changes and anything already staged. `--include-untracked` also stages new files that Git does not ignore.

Push sends existing commits in the same order. It uses each branch's push remote or upstream, with `origin` as the fallback. Git verifies that submodule commits referenced by a push are available in their remotes. A clean detached submodule at its recorded commit has no branch to push. Switch any detached checkout with local work to a branch before using the wrapper.

## Pull

Pull checks for tracked changes, fetches configured upstream branches, and checks for divergence before moving existing worktrees. It uses fast-forwards and keeps a local branch that is already ahead. A detached submodule follows its parent's recorded commit. A checked-out branch stays attached and must contain the parent's new pin. If its branch advances beyond that pin, run `commit` to record the newer commit in the parent when you're ready.

Pull initializes newly added submodules using normal Git rules and the URLs recorded in the parent revision.

## Git Cola

Install Git Cola separately and make `git-cola` or `git cola` available. `cola` opens one window per worktree, so you can stage, inspect, and edit each repository individually. For a Git Cola executable installed outside PATH, run `./git-all.sh cola --executable "/path/to/git-cola"` or the equivalent Windows command.
# Publishing a fresh baseline

Run `./git-all.sh publish-baseline` to check the six `origin/main` destinations from the initialized checkout. On Windows use `git-all.bat publish-baseline`. Add `--apply` to replace the remote `main` branches using Git leases. The five submodules publish first and the collector publishes last. Use the regular `push` command for subsequent development commits.

