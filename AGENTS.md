# Apex Relay releases

Keep Linux and Windows x64 on the same game and engine versions, features, and runtime assets in every update. Read the game version from `VERSION` and the required JSD release from `ENGINE_VERSION` in build and packaging entry points.

Increase the patch number in `VERSION` for every new feature request unless a different release version is requested. Keep the compatible source component and engine versions independent of that build number.

Check both platform installers. Build and test on Linux. On Windows, build Release and Debug with `build.bat ENGINE_DIR --configuration CONFIG --build-tests`, then run `test.bat --matrix` to check both binaries, tests, and renderer startup. Report any native check the available environment cannot run.
