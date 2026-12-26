#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run from the repository root with an existing Termux SDK and trusted local packs.
set -euo pipefail
: "${EARTHFORGE_MAP_PACK:?Set the regional vector pack root}"
: "${EARTHFORGE_ASSET_ROOT:?Set the imagery catalog root}"
unset EARTHFORGE_CI_NATIVE
osg=$(bash scripts/setup_native.sh --openscenegraph --paths)
earth=$(bash scripts/setup_native.sh --osgearth --paths)
export OSG_LIBRARY_PATH="$osg/lib:$earth/lib"
export LD_LIBRARY_PATH="$OSG_LIBRARY_PATH:$PREFIX/lib"
build=build/viewer-osgearth
cmake --preset viewer-osgearth -DEARTHFORGE_ENABLE_VECTOR_PACK=ON \
    -DEARTHFORGE_BUILD_BENCHMARKS=OFF -DBUILD_TESTING=ON
cmake --build "$build" --parallel 2 --target osgearth_vector_probe vector_pack_test \
    map_pack_test geography_test earthforge-viewer
"$build/osgearth_vector_probe" --fixture
ctest --test-dir "$build" --output-on-failure --no-tests=error \
    -R '^(map_pack|vector_pack|geography)[.]'
lat=${1:-42.3314}
lon=${2:--83.0458}
zoom=${3:-14}
"$build/osgearth_vector_probe" --pack "$EARTHFORGE_MAP_PACK" "$lat" "$lon" "$zoom"
"$build/earthforge-viewer" --backend osgearth --asset-root "$EARTHFORGE_ASSET_ROOT" \
    --map-pack "$EARTHFORGE_MAP_PACK" --native-roads --explore --touch-controls \
    --latitude "$lat" --longitude "$lon" --zoom "$zoom" --fixed-size --width 1050 --height 2100
