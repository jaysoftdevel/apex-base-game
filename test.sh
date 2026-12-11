#!/usr/bin/env bash
set -euo pipefail
relay_root=$(cd -- "$(dirname -- "$0")" && pwd -P)
relay_configuration=${RACE_BUILD_TYPE:-Release}
relay_headless=0
while (( $# )); do
    case $1 in
        --configuration) (( $# > 1 )) || exit 2; relay_configuration=$2; shift ;;
        --headless) relay_headless=1 ;;
        --matrix) ;;
        --help) printf 'Usage: test.sh [--configuration Release|Debug] [--headless]\n'; exit 0 ;;
        *) printf 'Unexpected test option %s\n' "$1" >&2; exit 2 ;;
    esac
    shift
done
case ${relay_configuration,,} in
    release) relay_configuration=Release; relay_mode=release ;;
    debug) relay_configuration=Debug; relay_mode=debug ;;
    *) printf 'Choose Release or Debug.\n' >&2; exit 2 ;;
esac
if (( relay_headless )); then
    if [[ $relay_mode == debug ]]; then relay_mode=headless-debug; else relay_mode=headless; fi
fi
relay_output=${RACE_BUILD_DIR:-"$relay_root/build/$relay_mode"}
for relay_test in relay-tests relay-audio-tests; do
    if [[ ! -x $relay_output/$relay_test ]]; then
        printf 'Missing %s/%s. Compile tests with ./build.sh --build-tests.\n' "$relay_output" "$relay_test" >&2
        exit 1
    fi
done
relay_cmake=$(command -v "${CMAKE:-cmake}" || true)
relay_ctest=${relay_cmake%/*}/ctest
if [[ -z $relay_cmake || ! -x $relay_ctest ]]; then
    printf 'Missing CTest beside the configured CMake executable.\n' >&2
    exit 1
fi
"$relay_ctest" --test-dir "$relay_output" -C "$relay_configuration" --output-on-failure
