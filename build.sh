#!/usr/bin/env bash
set -euo pipefail

usage() {
    printf 'Usage: %s [path/to/jsd-game-engine] [--configuration Release|Debug] [--jobs N] [--headless] [--build-tests] [--target TARGET]\n' "${0##*/}" >&2
    exit 2
}

relay_root=$(cd -- "$(dirname -- "$0")" && pwd -P)
relay_engine_argument=
relay_headless=OFF
relay_configuration=${RACE_BUILD_TYPE:-Release}
relay_tests=
relay_target=apex-relay
relay_jobs=${RACE_JOBS:-$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || printf '1')}
while (( $# > 0 )); do
    case $1 in
        --configuration)
            (( $# >= 2 )) || usage
            relay_configuration=$2
            shift
            ;;
        --jobs)
            (( $# >= 2 )) || usage
            relay_jobs=$2
            shift
            ;;
        --target)
            (( $# >= 2 )) || usage
            relay_target=$2
            shift
            ;;
        --headless) relay_headless=ON ;;
        --build-tests|--test) relay_tests=1 ;;
        -*) usage ;;
        *)
            [[ -z $relay_engine_argument ]] || usage
            relay_engine_argument=$1
            ;;
    esac
    shift
done
case ${relay_configuration,,} in
    release) relay_configuration=Release; relay_mode=release ;;
    debug) relay_configuration=Debug; relay_mode=debug ;;
    *) usage ;;
esac
if [[ $relay_headless == ON ]]; then
    if [[ $relay_configuration == Debug ]]; then relay_mode=headless-debug; else relay_mode=headless; fi
fi

if [[ -z $relay_engine_argument ]]; then
    relay_reference=../3d-engine
    if [[ -f $relay_root/engine-relative.txt ]]; then
        IFS= read -r relay_reference < "$relay_root/engine-relative.txt" || [[ -n $relay_reference ]]
        relay_reference=${relay_reference%$'\r'}
    fi
    relay_engine_argument=$relay_root/$relay_reference
fi
if [[ ! -d $relay_engine_argument ]]; then
    printf 'Engine directory does not exist: %s\n' "$relay_engine_argument" >&2
    exit 2
fi

relay_engine=$(cd -- "$relay_engine_argument" && pwd -P)
relay_cmake=${CMAKE:-cmake}
relay_build=${RACE_BUILD_DIR:-"$relay_root/build/$relay_mode"}
if [[ ! $relay_jobs =~ ^[1-9][0-9]*$ ]]; then
    printf 'RACE_JOBS or --jobs must be a positive integer.\n' >&2
    exit 2
fi
if ! command -v "$relay_cmake" > /dev/null; then
    printf 'CMake 3.21 or newer is required. See the attached engine\047s docs/BUILDING.md for dependencies.\n' >&2
    exit 1
fi

relay_options=("$relay_engine" "$relay_build" "$relay_cmake" "$relay_configuration" "$relay_jobs" "$relay_headless" --target "$relay_target")
if [[ -n $relay_tests ]]; then relay_options+=(--build-tests); fi
if ! command -v python3 >/dev/null 2>&1; then
    printf 'Missing build requirement: Python 3.10 or newer.\n' >&2
    exit 1
fi
exec python3 -B "$relay_root/tools/build_linux.py" "${relay_options[@]}"
