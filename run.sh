#!/usr/bin/env bash
set -euo pipefail

relay_root=$(cd -- "$(dirname -- "$0")" && pwd -P)
relay_configuration=${RACE_BUILD_TYPE:-Release}
relay_headless=0
while (( $# )); do
    case $1 in
        --debug) relay_configuration=Debug ;;
        --release) relay_configuration=Release ;;
        --headless) relay_headless=1 ;;
        --help) printf 'Usage: run.sh [--debug | --release] [--headless] [GAME ARGUMENTS]\n'; exit 0 ;;
        *) break ;;
    esac
    shift
done
case ${relay_configuration,,} in
    release) relay_mode=release; relay_configuration=Release ;;
    debug) relay_mode=debug; relay_configuration=Debug ;;
    *) printf 'RACE_BUILD_TYPE must be Release or Debug.\n' >&2; exit 2 ;;
esac
if (( relay_headless )); then
    if [[ $relay_mode == debug ]]; then relay_mode=headless-debug; else relay_mode=headless; fi
fi
relay_build_dir=${RACE_BUILD_DIR:-"$relay_root/build/$relay_mode"}
relay_binary=$relay_build_dir/apex-relay
if [[ ! -x $relay_binary ]]; then
    printf 'Missing executable %s. Run ./build.sh for this configuration.\n' "$relay_binary" >&2
    exit 1
fi
relay_sdl_dir=${relay_binary%/*}/jsd/dependencies/sdl2
if [[ -f $relay_sdl_dir/libSDL2-2.0.so.0 ]]; then
    relay_sdl_dir=$(cd -- "$relay_sdl_dir" && pwd -P)
    export LD_LIBRARY_PATH="$relay_sdl_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
if [[ ! -r $relay_root/VERSION ]]; then
    printf 'Missing game version file %s/VERSION.\n' "$relay_root" >&2
    exit 1
fi
IFS= read -r relay_version < "$relay_root/VERSION"
if ! relay_actual=$("$relay_binary" --version); then
    printf 'Could not start %s. Check the runtime dependencies reported above.\n' "$relay_binary" >&2
    exit 1
fi
if [[ $relay_actual != "Apex Relay ${relay_version%$'\r'}" ]]; then
    printf 'Rebuild with ./build.sh. %s reports %s.\n' "$relay_binary" "$relay_actual" >&2
    exit 1
fi
if [[ $# == 1 && $1 == --version ]]; then
    printf '%s\n' "$relay_actual"
    exit 0
fi
if [[ $# == 1 && ( $1 == --gpu-info || $1 == --backend-info || $1 == --verify-renderer ) ]]; then
    exec "$relay_binary" "$@"
fi
if ! command -v python3 >/dev/null 2>&1; then
    printf 'Missing launch requirement: Python 3.10 or newer for asset validation.\n' >&2
    exit 1
fi
python3 -B "$relay_root/tools/check_assets.py" "$relay_build_dir/assets" \
    --build-dir "$relay_build_dir" --configuration "$relay_configuration"
# An ordinary source launch opens the developer garage. Diagnostic arguments keep their own mode.
if (( $# == 0 )); then
    exec "$relay_binary" --dev-garage
fi
exec "$relay_binary" "$@"
