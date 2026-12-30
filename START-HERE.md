# Apex Base Game 0.0.5

The full baseline initializer creates this collector and checks out all five components. The GitHub layout is available with `git clone --recurse-submodules https://github.com/jaysoftdevel/apex-base-game.git` after the repos are published. See `SUBMODULES.md` for links and Git workflows.

| Folder | Owns | Build dependencies |
|---|---|---|
| `game-engine/` | JSD 0.5.172, rendering, lighting, shadows, collision and rigid-body physics | Bundled SDL2 and Jolt sources, platform SDK |
| `apex-world/` | Glassport playfield, highways, tracks, terrain, navigation and scenery generation | `game-engine` |
| `apex-car-models/` | Vehicle simulation, tires, drivetrain, damage, model loading and GLB catalog integration | `game-engine`, `apex-world` |
| `game-assets/` | Level art, textures, fonts, sound effects and music | The engine’s material cooker |
| `car-assets/` | All vehicle GLBs in `assets/vehicles/`, plus engine sounds in `assets/audio/` | Python with NumPy and SciPy for new cars |
| Workspace root | Game rules, traffic, UI, save/load, benchmarks and release assembly | All five components |

Run the following commands from `apex-base-game`.

## Build and package the full game

### Linux

Python 3.10+, CMake 3.21+, a C++20 toolchain and desktop graphics development headers are required. The bundled engine’s `game-engine/install_deps.sh` installs the desktop build dependencies on supported distributions.

```bash
./build-release.sh --jobs 8
```

The package is written to `build/release/release/Release/apex-relay-v0.0.5-linux-x86_64.zip`. Extract it and run `./play.sh`. With `--headless`, the script creates a separately named EGL validation package for testing on systems without desktop headers.

### Windows

Textured vehicle paint uses Pillow. If the build interpreter lacks a working JPEG or PNG decoder, the importer can load the bundled offline Pillow wheel for standard x64 CPython 3.10 through 3.15. Keep the files in `python-wheels/` available. See [vehicle inputs](VEHICLES.md) for troubleshooting.

Use Python 3.10+, CMake 3.21+, Visual Studio 2022 or 2026 with the x64 C++ workloads, Windows SDK and DXC. `game-engine/install_deps.bat` handles prerequisite setup on supported machines. Pass `--dxc PATH` or `--agility-sdk PATH` if those tools are installed in custom locations.

```bat
build-release.bat --jobs 8
```

The package is written to `build\win\release\Release\apex-relay-v0.0.5-windows-x64.zip`. Extract it and run `play.bat`. The engine uses Direct3D 12. The packager bundles the matching SDL2 DLL, available MSVC redistributable DLLs and the Agility runtime when configured.

Both scripts compile the shared CMake dependency graph, cook the three runtime packs and assemble one archive with the executable, launcher, runtime assets and notices. A new archive replaces the output only after staging and compression succeed. `RACE_BUILD_DIR` can select an out-of-source build tree. Run `build.sh` or `build.bat` for a development build with loose assets.

## Build or clean one component

Each component has `build.sh` and `clean.sh` for Linux, plus `build.bat` and `clean.bat` for Windows. For example, run `./apex-world/build.sh --jobs 8` or `apex-world\build.bat --jobs 8`. Code builds compile their dependencies. The world library builds independently. The car library uses the GLBs to generate the catalog. Game-assets builds the world and game packs, and car-assets builds the vehicle pack.

Each standalone component build uses its own build directory. The four Apex modules put their outputs in `build/components/`, and the engine’s SDK build uses `game-engine/build/`. Component clean scripts remove the outputs of that component’s standalone build. Use root `./clean.sh` or `clean.bat` for the integrated build and its release archives.

## Bring over changes from Apex Relay 0.100.31

The runtime comes from Apex Relay 0.100.31. Modular package versions start at 0.0.1, and the engine API stays on JSD 0.5.172. Use a fresh build directory. Existing saves remain in the usual Apex Relay profile directory.

- Project-level files, race rules, UI and orchestration are at the root. Merge your local changes into the supplied files.
- Use `SOURCE-MAP.tsv` to locate every previous C++ file. Road marking calculations formerly inside `src/traffic.cpp` moved to `apex-world/src/city/road_markings.cpp`.
- Move changes under old `assets/glassport/` and other non-vehicle `assets/` paths into the equivalent locations under `game-assets/assets/`.
- Put all vehicle GLBs in `car-assets/assets/vehicles/`. Keep the audio under `car-assets/assets/audio/`.
- To build against an existing JSD 0.5.172 checkout, pass its path to either release script as the first positional argument. The version check accepts the existing compatible engine source tree.

The build imports GLB vehicles before compiling the game. Install NumPy and SciPy in the build Python environment. See the [vehicle input guide](VEHICLES.md). Local Blender projects remain editable and outside the build inputs.
