#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
exec env -u LIBGL_ALWAYS_SOFTWARE \
    DISPLAY="${DISPLAY:-:1}" EGL_PLATFORM=surfaceless SDL_VIDEODRIVER=x11 \
    MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink \
    ./build/viewer-termux/earthforge-viewer --backend maplibre \
    --map-pack "${EARTHFORGE_MAP_PACK:-$HOME/.local/share/openroadcode}" \
    --scenario data/detroit.scenario --width 1050 --height 590 "$@"
