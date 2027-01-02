#!/usr/bin/env bash
set -euo pipefail

relay_root=$(cd -- "$(dirname -- "$0")" && pwd -P)
relay_configuration=${RACE_BUILD_TYPE:-Release}
relay_headless=0
relay_nvidia=0
relay_graphics_check=0
while (( $# )); do
    case $1 in
        --debug) relay_configuration=Debug ;;
        --release) relay_configuration=Release ;;
        --headless) relay_headless=1 ;;
        --nvidia) relay_nvidia=1 ;;
        --graphics-check) relay_graphics_check=1 ;;
        --allow-software) export APEX_ALLOW_SOFTWARE=1 ;;
        --help)
            printf '%s\n' 'Usage: run.sh [--debug | --release] [--headless] [--nvidia] [--allow-software] [--graphics-check | GAME ARGUMENTS]' \
                '  --nvidia          Request NVIDIA PRIME render offload for this launch.' \
                '  --allow-software  Allow a CPU renderer for deliberate testing on this launch.' \
                '  --graphics-check  Check host graphics and the actual game GPU without opening the garage.'
            exit 0 ;;
        *) break ;;
    esac
    shift
done
if (( relay_nvidia )); then
    export __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia
    unset LIBGL_ALWAYS_SOFTWARE
fi
if (( relay_graphics_check )); then
    if (( $# )); then
        printf '%s\n' '--graphics-check takes no game arguments.' >&2
        exit 2
    fi
    printf 'Session %s  DISPLAY=%s  WAYLAND_DISPLAY=%s\n' \
        "${XDG_SESSION_TYPE:-unknown}" "${DISPLAY:-unset}" "${WAYLAND_DISPLAY:-unset}"
    for key in SDL_VIDEODRIVER SDL_VIDEO_X11_FORCE_EGL LIBGL_ALWAYS_SOFTWARE \
               MESA_GL_VERSION_OVERRIDE MESA_GLSL_VERSION_OVERRIDE DRI_PRIME \
               __NV_PRIME_RENDER_OFFLOAD __GLX_VENDOR_LIBRARY_NAME APEX_ALLOW_SOFTWARE; do
        if [[ -v $key ]]; then printf '%s=%s\n' "$key" "${!key}"; fi
    done
    if [[ -n ${DISPLAY:-} ]] && command -v glxinfo >/dev/null 2>&1; then
        glxinfo -B || printf '%s\n' 'GLX host check failed. Continuing with the game probe.' >&2
    else
        printf '%s\n' 'GLX host check skipped. DISPLAY or glxinfo unavailable.'
    fi
    if command -v nvidia-smi >/dev/null 2>&1; then
        if [[ -r /sys/module/nvidia/version ]]; then
            printf 'Loaded NVIDIA kernel module %s\n' "$(< /sys/module/nvidia/version)"
        fi
        if command -v modinfo >/dev/null 2>&1 && module=$(modinfo -F version nvidia 2>/dev/null); then
            printf 'NVIDIA kernel module on disk for %s  %s\n' "$(uname -r)" "$module"
        fi
        if nv_info=$(LC_ALL=C nvidia-smi --query-gpu=name,driver_version --format=csv,noheader 2>&1); then
            printf '%s\n' "$nv_info"
        else
            printf '%s\n' "$nv_info" >&2
            if [[ $nv_info == *'Driver/library version mismatch'* ]]; then
                printf '%s\n' 'NVIDIA driver and libraries disagree. Save your work and reboot Linux.' \
                    'Then verify nvidia-smi and glxinfo -B in the desktop session.' >&2
            fi
            printf '%s\n' 'NVIDIA driver query failed. Continuing with the game probe.' >&2
        fi
    fi
    set -- --graphics-check
fi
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
if [[ $# == 1 && ( $1 == --graphics-check || $1 == --gpu-info || $1 == --backend-info || $1 == --verify-renderer ) ]]; then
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
