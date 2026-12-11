# Git workflow for Apex Game Base 0.0.1

The GitHub baseline includes the launchers and configures the GitHub remotes. See `GIT-RECURSIVE.md` for the recursive wrapper and `SUBMODULES.md` for the two-level repository layout.

## Publish the five modules

Run from the root of Apex Game Base. The same commit message is used for each module with changes.

| Platform | Command |
|---|---|
| Linux | `./git-push-all.sh "Update game components"` |
| Windows | `git-push-all.bat "Update game components"` |

For registered Git submodules, add `--push-base` to also record their new commit pointers in the collector and publish its branch after the modules succeed. This collector commit covers only the submodule pointers. The collector needs its own branch and remote for this option.

## Publish one module

Each of the five modules has `git-push.sh` and `git-push.bat`. For example, from Apex Game Base run `./apex-world/git-push.sh "Refine the junction layout"` on Linux or `apex-world\git-push.bat "Refine the junction layout"` on Windows.

## Options and Git behavior

- `--dry-run` shows the repositories, branches and remotes without contacting them. It works without a commit message.
- The scripts commit tracked edits and previously staged files. Add `--include-untracked` to include new files that Git does not ignore. Use that flag when publishing the new scripts for the first time, or stage the new files explicitly.
- On an attached branch, the script honors the configured push remote, then the upstream remote, then `origin`. It uses the upstream branch when pushing to that remote, otherwise the local branch name.
- A detached submodule follows the branch in `.gitmodules` or the locally known default branch for its push remote. If neither is configured, switch the module to its intended branch or set a branch with `git submodule set-branch --branch main -- apex-world`, substituting your branch and module.
- A clean module can push existing commits without a commit message. Pushing uses Git's normal fast-forward rules. If a later repository fails, the script identifies which pushes already succeeded so you can fix the problem and rerun it.
