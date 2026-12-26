#!/usr/bin/env bash
set -euo pipefail

if (( $# != 0 )); then
    printf 'Usage: [RACE_BUILD_DIR=/path/to/build] %s\n' "${0##*/}" >&2
    exit 2
fi

relay_root=$(cd -- "$(dirname -- "$0")" && pwd -P)
relay_default=$relay_root/build
relay_custom=

if [[ -L $relay_default || ( -e $relay_default && ! -d $relay_default ) ]]; then
    printf 'Expected a local build directory at %s\n' "$relay_default" >&2
    exit 2
fi

if [[ -n ${RACE_BUILD_DIR:-} && ( -e $RACE_BUILD_DIR || -L $RACE_BUILD_DIR ) ]]; then
    if [[ ! -d $RACE_BUILD_DIR ]]; then
        printf 'Expected a directory in RACE_BUILD_DIR: %s\n' "$RACE_BUILD_DIR" >&2
        exit 2
    fi
    relay_custom=$(cd -- "$RACE_BUILD_DIR" && pwd -P)
    if [[ $relay_custom == "$relay_default" || $relay_custom == "$relay_default/"* ]]; then
        relay_custom=
    elif [[ $relay_custom == / || "$relay_root/" == "$relay_custom/"* ]] ||
        ! grep -Fqx -- "CMAKE_HOME_DIRECTORY:INTERNAL=$relay_root" "$relay_custom/CMakeCache.txt" 2>/dev/null; then
        printf 'RACE_BUILD_DIR does not belong to an out-of-source Apex Relay build: %s\n' "$relay_custom" >&2
        exit 2
    fi
fi

if [[ -f "$relay_root/car-assets/assets/vehicles/.apex-extracted.json" ]]; then
    python3 -B "$relay_root/tools/vehicle_extract.py" --clean
fi

for relay_path in "$relay_default" "$relay_custom"; do
    if [[ -n $relay_path && -d $relay_path ]]; then
        rm -rf -- "$relay_path"
        printf 'Removed %s\n' "$relay_path"
    fi
done
