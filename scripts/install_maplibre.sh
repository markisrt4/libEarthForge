#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Linux flags and archive layout adapted from OpenRoadCode (docs/OpenRoadCode-LICENSE).
source "$(dirname "${BASH_SOURCE[0]}")/native_sdk.sh"
compatible() {
    [[ -f "$build/CMakeCache.txt" && -d "$src/include/mbgl" ]] &&
    [[ "$(git -C "$src" rev-parse HEAD)" == "$MAPLIBRE_REV" ]] &&
    git -C "$src" --no-optional-locks diff --quiet HEAD &&
    grep -Fxq "CMAKE_HOME_DIRECTORY:INTERNAL=$src" "$build/CMakeCache.txt" &&
    grep -Eq '^MLN_WITH_OPENGL:BOOL=(ON|TRUE|1)$' "$build/CMakeCache.txt" &&
    grep -Eq '^MLN_WITH_WAYLAND:BOOL=(ON|TRUE|1)$' "$build/CMakeCache.txt" &&
    grep -Eq '^MLN_WITH_RTTI:BOOL=(OFF|FALSE|0)$' "$build/CMakeCache.txt" &&
    for archive in mbgl-core mbgl-vendor-{parsedate,csscolorparser,nunicode,sqlite} mbgl-{harfbuzz,freetype} \
        vendor/maplibre-tile-spec/cpp/{mlt-cpp,fastpfor-lib}; do
        [[ -s "$build/$(dirname "$archive")/lib${archive##*/}.a" ]] || return 1
    done && ar t "$build/libmbgl-core.a" | grep 'headless_frontend.cpp' >/dev/null
}
src="$(realpath -m "${MAPLIBRE_SRC:-/src/maplibre-native}")"
build="${MAPLIBRE_BUILD:-${BUILD_DIR:-build-linux-opengl}}"
[[ "$build" = /* ]] || build="$src/$build"
build="$(realpath -m "$build")"
if compatible && publish_sdk maplibre "$src" "$build"; then
    echo "Reusing read-only MapLibre build at $build"
    exit 0
else
    echo "No compatible existing MapLibre build. Provisioning pinned SDK."
    prepare_sdk maplibre maplibre/maplibre-native "$MAPLIBRE_REV"
    cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DMLN_WITH_OPENGL=ON -DMLN_WITH_X11=OFF -DMLN_WITH_WAYLAND=ON \
        -DMLN_WITH_RTTI=OFF -DMLN_WITH_GLFW=OFF
    cmake --build "$build" --target mbgl-core --parallel "$jobs"
    compatible || die "Missing pinned Linux OpenGL headless archives in $build"
fi
publish_sdk maplibre "$src" "$build"
