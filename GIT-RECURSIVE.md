# Recursive Git and Git Cola

Run the collector's `git-all.sh` on Linux or `git-all.bat` on Windows. Both take the same arguments and work through nested submodules.

| Action | Windows PowerShell | Linux |
| --- | --- | --- |
| Get the collector's recorded versions | `.\git-all.bat pull` | `./git-all.sh pull` |
| Commit tracked changes and submodule pins | `.\git-all.bat commit -m "Describe changes"` | `./git-all.sh commit -m "Describe changes"` |
| Push every submodule and the collector | `.\git-all.bat push` | `./git-all.sh push` |
| Push submodules only | `.\git-all.bat push-submodules` | `./git-all.sh push-submodules` |
| Open all repositories in Git Cola | `.\git-all.bat cola` | `./git-all.sh cola` |

Use `--branch main` with either push command to publish submodules to `origin/main`, the branch configured in the Apex repository manifest. The push default is the literal branch `origin/man`, which Git creates if it is missing. The collector uses its configured push destination.

## Commit and push

The wrapper commits the deepest submodules first and records their new commit IDs in parent commits. It includes tracked changes and anything already staged. Add `--include-untracked` to stage new files that Git does not ignore. When a detached submodule has changes to commit, the wrapper creates a local `apex-work/…` branch for those changes.

Push fetches and checks all destinations before publishing. It accepts both detached and attached commits, uses regular fast-forward pushes, and verifies each remote branch tip before continuing with its parent. With `--dry-run`, push still fetches and checks the destinations. Uncommitted files stay local.

## Pull

Pull fetches the collector's upstream and fast-forwards it when possible. Each submodule checks out the exact commit recorded by its parent. A local submodule branch can fast-forward to that commit, or it is preserved at its current tip while the checkout follows the parent. Pull also initializes missing submodules.

Pull protects local changes in any checkout it needs to move. It also stops for staged submodule pin changes or an unpublished detached commit that the incoming pin would leave behind. `pull --dry-run` previews the planned kind of operation using local state. Run `commit` and `cola` with `--dry-run` to preview them locally too.

## Git Cola

Install Git Cola separately and make `git-cola` or `git cola` available. `cola` opens one window per worktree, so you can stage, inspect, and edit each repository individually. For a Git Cola executable installed outside PATH, run `./git-all.sh cola --executable "/path/to/git-cola"` or the equivalent Windows command.
# Publishing a fresh baseline

Run `./git-all.sh publish-baseline` to check the six `origin/main` destinations from the initialized checkout. On Windows use `git-all.bat publish-baseline`. Add `--apply` to replace the remote `main` branches using Git leases. The five submodules publish first and the collector publishes last. Use the regular `push` command for subsequent development commits.

