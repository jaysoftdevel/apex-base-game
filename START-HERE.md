# Apex Base Game 0.2.20

The full baseline initializer creates this collector and checks out all five components. The GitHub layout is available with `git clone --recurse-submodules https://github.com/jaysoftdevel/apex-base-game.git` after the repos are published. See `SUBMODULES.md` for links and Git workflows.

| Folder | Owns | Build dependencies |
|---|---|---|
| `game-engine/` | JSD 0.5.180, rendering, lighting, shadows, collision and rigid-body physics | Bundled SDL2 and Jolt sources, platform SDK |
| `apex-world/` | Glassport playfield, highways, tracks, terrain, navigation and scenery generation | `game-engine` |
| `apex-car-models/` | Vehicle simulation, tires, drivetrain, damage, model loading and GLB catalog integration | `game-engine`, `apex-world` |
| `game-assets/` | Level art, textures, fonts, sound effects and music | The engine’s material cooker |
| `car-assets/` | Vehicle GLBs and [player stats](VEHICLES.md#player-car-stats) in `assets/vehicles/` | NumPy, SciPy and Pillow via pip in `build/.venv` |
| Workspace root | Game rules, traffic, UI, save/load, benchmarks and release assembly | All five components |

Run the following commands from `apex-base-game`.

## Body workshop

Choose a car in **Garage → Car model**, then open **Body workshop**. Select **Full kit** in the **Part** row or pick a panel. Cycle the design and toggle **Intake** on a non-factory hood. The **Finish** row switches a selected design or full kit between **Body color** and **Carbon**. Both finishes come with the part. Body-colored pieces follow your respray. To combine finishes, fit the kit and then change the finish of the individual panels. The full kit shows **Mixed** when the panels have different finishes.

Each kit has six clickable inspection views. Select **Arches** twice to inspect the rear axle. Scroll to zoom, drag with the middle mouse button to orbit and drag with the right button to pan. **Compare** shows the fitted parts. Confirm with **Fit kit** or **Fit part**. In career, visit a body shop with the required grade and level.

Keep the supplied add-on GLBs in `car-assets/assets/vehicles/body/`. Each uses the stable vehicle stem associated with its matching HD player model. The build stages the parts for installed cars automatically. Run the normal game build after applying the update. The profile’s companion `.expansions.json` lists the installed kit, each selected part and its material, inventory, tuning and performance hardware per car. The game regenerates the JSON from the native save.

## Build and package the full game

### Build environment

Use standard x64 CPython 3.10–3.15 with `venv` and `ensurepip`. Ubuntu may require the matching `python3-venv` package. On Windows include pip when installing Python. With those available, run the usual build command. Direct CMake configurations use the same setup.

The first build runs pip inside `build/.venv`. It downloads the versions listed in [requirements-build.txt](requirements-build.txt) and checks their SHA-256 hashes, dependency compatibility, native imports and JPEG/PNG codecs. Normal pip index, proxy, CA and cache settings apply. For a private mirror set `PIP_INDEX_URL` before building. Keep all three pinned packages available for your Python version and platform.

A healthy environment is reused. Changing the requirements or Python version, moving the checkout or cleaning the build tree can trigger a fresh installation. Close other builds and leave the environment before changing interpreters. Run `python3 tools/build_python.py --check` to validate it or `python3 tools/build_python.py --repair` to rebuild it. On Windows use `py -3` in place of `python3`. An existing unmanaged environment is preserved. If setup reports one at `build/.venv`, move it aside before building.

### Linux

For a source checkout, run `./build.sh` and then `./run.sh`. Use `./run.sh --graphics-check` to print the session, available host driver information and the game's selected GPU without loading vehicle assets. On a hybrid system configured for NVIDIA PRIME, try `./run.sh --nvidia --graphics-check` and `./run.sh --nvidia`. This selection only affects that invocation. Look for **Rendering hardware accelerated**. When `nvidia-smi` reports a driver/library mismatch, save your work and restart Ubuntu. Then verify `nvidia-smi`, `glxinfo -B` and the game check again.

On Linux, gameplay and on-screen drive benchmarks stop before scene loading if the driver selects a CPU renderer such as llvmpipe. For a deliberate software test use `./run.sh --allow-software` or set `APEX_ALLOW_SOFTWARE=1` for one launch. The graphics check still returns 30 for a software renderer. Explicit offscreen tests and `--gpu-info` remain available.

Standard x64 CPython 3.10–3.15 with venv, CMake 3.21+, a C++20 toolchain and desktop graphics development headers are required. The bundled engine’s `game-engine/install_deps.sh` installs the desktop build dependencies on supported distributions.

```bash
./build-release.sh --jobs 8
```

The package is written to `build/release/release/Release/apex-relay-v0.2.20-linux-x86_64.zip`. Extract it and run `./play.sh`. With `--headless`, the script creates a separately named EGL validation package for testing on systems without desktop headers.

### Windows

Use standard x64 CPython 3.10–3.15 with venv, CMake 3.21+, Visual Studio 2022 or 2026 with the x64 C++ workloads, Windows SDK and DXC. `game-engine/install_deps.bat` handles prerequisite setup on supported machines. Pass `--dxc PATH` or `--agility-sdk PATH` if those tools are installed in custom locations.

```bat
build-release.bat --jobs 8
```

The package is written to `build\win\release\Release\apex-relay-v0.2.20-windows-x64.zip`. Extract it and run `play.bat`. The engine uses Direct3D 12. The packager bundles the matching SDL2 DLL, available MSVC redistributable DLLs and the Agility runtime when configured.

Both scripts compile the shared CMake dependency graph, cook the three runtime packs and assemble one archive with the executable, launcher, runtime assets and notices. A new archive replaces the output only after staging and compression succeed. `RACE_BUILD_DIR` can select an out-of-source build tree. Run `build.sh` or `build.bat` for a development build with loose assets.

## Build or clean one component

Each component has `build.sh` and `clean.sh` for Linux, plus `build.bat` and `clean.bat` for Windows. For example, run `./apex-world/build.sh --jobs 8` or `apex-world\build.bat --jobs 8`. Code builds compile their dependencies. The world library builds independently. The car library uses the GLBs to generate the catalog. Game-assets builds the world and game packs, and car-assets builds the vehicle pack.

Each standalone component build uses its own build directory. The four Apex modules put their outputs in `build/components/`, and the engine’s SDK build uses `game-engine/build/`. Component clean scripts remove the outputs of that component’s standalone build. Use root `./clean.sh` or `clean.bat` for the integrated build and its release archives.

## Bring over changes from Apex Relay 0.100.31

The 0.2.x patch series starts from Apex Relay 0.2.0. Apex Relay 0.2.20 uses JSD 0.5.180. Use a fresh build directory. Existing saves remain in the usual Apex Relay profile directory.

- Project-level files, race rules, UI and orchestration are at the root. Merge your local changes into the supplied files.
- Use `SOURCE-MAP.tsv` to locate every previous C++ file. Road marking calculations formerly inside `src/traffic.cpp` moved to `apex-world/src/city/road_markings.cpp`.
- Move changes under old `assets/glassport/` and other non-vehicle `assets/` paths into the equivalent locations under `game-assets/assets/`.
- Put all vehicle GLBs in `car-assets/assets/vehicles/`. Keep each player’s `.stats.json` beside its GLB. The game synthesizes engine audio at runtime.
- To build against an existing JSD 0.5.180 checkout, pass its path to either release script as the first positional argument. The version check accepts the existing compatible engine source tree.

The build imports GLB vehicles before compiling the game. The importer uses the same pip-managed interpreter on both platforms. See the [vehicle input guide](VEHICLES.md). Local Blender projects remain editable and outside the build inputs.
