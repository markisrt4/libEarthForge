#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Linux flags and archive layout adapted from OpenRoadCode (docs/OpenRoadCode-LICENSE).
source "$(dirname "${BASH_SOURCE[0]}")/../native_sdk.sh"
prepare_sdk maplibre maplibre/maplibre-native "$MAPLIBRE_REV"
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DMLN_WITH_OPENGL=ON -DMLN_WITH_X11=OFF -DMLN_WITH_WAYLAND=ON \
        -DMLN_WITH_RTTI=OFF -DMLN_WITH_GLFW=OFF
cmake --build "$build" --target mbgl-core --parallel "$jobs"
# Export only headers, archive inputs and licensing. Never ship the checkout.
cd "$src"
for dir in include src platform/default/include vendor/unordered_dense/include \
    vendor/maplibre-native-base/include vendor/maplibre-native-base/deps/{geometry.hpp,geojson.hpp,variant,cheap-ruler-cpp}/include \
    vendor/rapidjson/include vendor/sqlite/include; do
    mkdir -p "$FORGE_BUILD_STAGE/source/$dir"
    cp -RL "$dir/." "$FORGE_BUILD_STAGE/source/$dir/"
done
cd "$build"
# The pinned upstream vendor recipe forces MLT_WITH_FASTPFOR=OFF.
grep -q "^MLT_WITH_FASTPFOR:BOOL=OFF$" CMakeCache.txt || die "Unexpected FastPFOR configuration"
mkdir -p "$FORGE_BUILD_STAGE/lib"
cp --parents libmbgl-core.a libmbgl-vendor-{parsedate,csscolorparser,nunicode,sqlite}.a \
    libmbgl-{harfbuzz,freetype}.a vendor/maplibre-tile-spec/cpp/libmlt-cpp.a "$FORGE_BUILD_STAGE/lib"
collect_notices
