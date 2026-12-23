#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
source "$repo/dependencies.env"
: "$FORGE_BUILD_STAGE" "$FORGE_NATIVE_WORK" "$PREFIX"
src="$FORGE_NATIVE_WORK/source"
build="$FORGE_NATIVE_WORK/build"
out="$FORGE_BUILD_STAGE"
jobs="${BUILD_JOBS:-$(nproc)}"
[[ "$jobs" =~ ^[1-9][0-9]*$ ]]
for tool in git cmake ninja clang++ pkg-config; do command -v "$tool" >/dev/null; done
pkg-config --exists egl glesv2 gl libcurl libuv libjpeg libwebp icu-uc icu-i18n libpng zlib
if [[ ! -d "$src/.git" ]]; then
    git init "$src"
    git -C "$src" remote add origin https://github.com/maplibre/maplibre-native.git
fi
if ! git -C "$src" cat-file -e "$MAPLIBRE_REV^{commit}" 2>/dev/null; then
    existing="${EARTHFORGE_MAPLIBRE_REFERENCE:-$HOME/src/maplibre-native}"
    if git -C "$existing" cat-file -e "$MAPLIBRE_REV^{commit}" 2>/dev/null; then
        git -C "$src" fetch "$existing" "$MAPLIBRE_REV"
    else
        git -C "$src" fetch --depth 1 origin "$MAPLIBRE_REV"
    fi
fi
if ! git -C "$src" rev-parse --verify HEAD >/dev/null 2>&1; then
    git -C "$src" checkout --detach "$MAPLIBRE_REV"
fi
[[ "$(git -C "$src" rev-parse HEAD)" == "$MAPLIBRE_REV" ]]
patch="$repo/scripts/sdk/termux-thread.patch"
if git -C "$src" diff --quiet HEAD; then
    git -C "$src" apply "$patch"
fi
git -C "$src" apply --reverse --check "$patch"
# Reject unrelated tracked changes.
git -C "$src" diff --quiet HEAD -- . ':(exclude)platform/default/src/mbgl/util/thread.cpp'
git -C "$src" submodule update --init --recursive
if command -v ccache >/dev/null; then
    export CCACHE_DIR="$FORGE_NATIVE_WORK/ccache"
    export CMAKE_CXX_COMPILER_LAUNCHER=ccache CMAKE_C_COMPILER_LAUNCHER=ccache
fi
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DMLN_WITH_OPENGL=ON -DMLN_WITH_EGL=ON -DMLN_WITH_X11=OFF \
    -DMLN_WITH_WAYLAND=ON -DMLN_WITH_RTTI=OFF -DMLN_WITH_GLFW=OFF
cmake --build "$build" --target mbgl-core --parallel "$jobs"
cd "$src"
for dir in include src platform/default/include vendor/unordered_dense/include \
    vendor/maplibre-native-base/include vendor/maplibre-native-base/deps/{geometry.hpp,geojson.hpp,variant,cheap-ruler-cpp}/include \
    vendor/rapidjson/include vendor/sqlite/include; do
    mkdir -p "$out/source/$dir"
    cp -RL "$dir/." "$out/source/$dir/"
done
mkdir -p "$out/licenses"
find . -type f \( -iname 'license*' -o -iname 'notice*' -o -iname 'copying*' \) -exec cp --parents {} "$out/licenses/" \;
cd "$build"
grep -q '^MLT_WITH_FASTPFOR:BOOL=OFF$' CMakeCache.txt
mkdir -p "$out/lib"
cp --parents libmbgl-core.a libmbgl-vendor-{parsedate,csscolorparser,nunicode,sqlite}.a \
    libmbgl-{harfbuzz,freetype}.a vendor/maplibre-tile-spec/cpp/libmlt-cpp.a "$out/lib"
