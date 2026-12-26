#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
assets=()
if [[ -n "${EARTHFORGE_MAP_PACK:-}" ]]; then
    assets+=(--map-pack "$EARTHFORGE_MAP_PACK")
fi
if [[ -n "${EARTHFORGE_SCENARIO:-}" ]]; then
    assets+=(--scenario "$EARTHFORGE_SCENARIO")
fi
viewer=(env -u LIBGL_ALWAYS_SOFTWARE \
    DISPLAY="${DISPLAY:-:1}" EGL_PLATFORM=surfaceless SDL_VIDEODRIVER=x11 \
    MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink \
    ./build/viewer-termux/earthforge-viewer --backend maplibre \
    "${assets[@]}" --fit-display --width 1280 --height 720 "$@")

# Launch the viewer, then foreground the existing X11 activity.
# Keep a direct execution path for unattended benchmarks or remote sessions.
if [[ "${EARTHFORGE_FOREGROUND_X11:-1}" == 0 ||
      ( -z "${TERMUX_VERSION:-}" && "${PREFIX:-}" != *com.termux* ) ]]; then
    exec "${viewer[@]}"
fi

"${viewer[@]}" &
viewer_pid=$!
trap 'kill "$viewer_pid" 2>/dev/null || true' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

am_bin="$(command -v am || true)"
am_bin="${am_bin:-/system/bin/am}"
if ! x11_launch_output="$("$am_bin" start --user 0 -n com.termux.x11/com.termux.x11.MainActivity 2>&1)"; then
    printf '%s\n' "$x11_launch_output" >&2
    echo "[!] Could not bring Termux:X11 to the foreground; open it manually." >&2
fi

status=0
wait "$viewer_pid" || status=$?
trap - EXIT
exit "$status"
