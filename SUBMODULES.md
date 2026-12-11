# Apex Base Game Git submodules

The collector is `jaysoftdevel/apex-base-game`. Its Git tree records a commit for each component, and `.gitmodules` provides the URLs.

| Checkout path | GitHub repository |
|---|---|
| `game-engine` | `https://github.com/jaysoftdevel/3d-engine.git` |
| `apex-world` | `https://github.com/jaysoftdevel/apex-world.git` |
| `apex-car-models` | `https://github.com/jaysoftdevel/apex-car-models.git` |
| `game-assets` | `https://github.com/jaysoftdevel/apex-assets.git` |
| `car-assets` | `https://github.com/jaysoftdevel/apex-car-assets.git` |

The GitHub-ready baseline uses JSD 0.5.106 from the published `3d-engine` repository and uses the existing Apex snapshots for the other four submodules. The new collector release is tagged `v0.0.1-github`.

Use `git-all.sh` or `git-all.bat` for recursive commit, push, pull and Git Cola. See `GIT-RECURSIVE.md` for details and `START-HERE.md` for build commands.

After publishing, a new machine can clone the full project with:

```bash
git clone --recurse-submodules https://github.com/jaysoftdevel/apex-base-game.git
```
