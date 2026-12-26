#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run from the repository root with an existing Termux SDK and trusted local packs.
set -euo pipefail
archive=${EARTHFORGE_ROAD_ARCHIVE:-}
if [[ -z $archive && -z ${EARTHFORGE_MAP_PACK:-} ]]; then
    archive="$HOME/.local/share/openroadcode/maps/vector/openroadcode.mbtiles"
fi
if [[ -n $archive && ! -f $archive ]]; then
    echo "Missing local road archive" >&2
    exit 1
fi
unset EARTHFORGE_CI_NATIVE
osg=$(bash scripts/setup_native.sh --openscenegraph --paths)
earth=$(bash scripts/setup_native.sh --osgearth --paths)
export OSG_LIBRARY_PATH="$osg/lib:$earth/lib${OSG_LIBRARY_PATH:+:$OSG_LIBRARY_PATH}"
export LD_LIBRARY_PATH="$osg/lib:$earth/lib:$PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
build=build/viewer-osgearth
cmake --preset viewer-osgearth -DEARTHFORGE_ENABLE_VECTOR_PACK=ON \
    -DEARTHFORGE_BUILD_BENCHMARKS=OFF -DBUILD_TESTING=ON
cmake --build "$build" --parallel 2 --target osgearth_vector_probe vector_pack_test \
    map_pack_test geography_test earthforge-viewer
"$build/osgearth_vector_probe" --fixture
ctest --test-dir "$build" --output-on-failure --no-tests=error \
    -R '^(map_pack|vector_pack|geography)[.]'
viewer=(--native-roads --explore --touch-controls --fixed-size
        --width 1050 --height 2100)
if [[ -n ${EARTHFORGE_ASSET_ROOT:-} ]]; then
    viewer+=(--asset-root "$EARTHFORGE_ASSET_ROOT")
fi
if [[ -n $archive ]]; then
    # Center of north-origin XYZ 14/4412/6061.
    lat=42.334184385939395
    lon=-83.045654296875
    zoom=14
    digest=$(sha256sum -- "$archive")
    revision=${digest%% *}
    dataset=${EARTHFORGE_ROAD_DATASET:-openroadcode}
    credit=${EARTHFORGE_ROAD_CREDIT:-"© OpenStreetMap contributors · ODbL"}
    "$build/osgearth_vector_probe" "$archive" "$dataset" "$revision" "$credit" 14 4412 6061
    viewer+=(--road-archive "$archive" --road-dataset "$dataset" --road-revision "$revision"
            --road-credit "$credit")
else
    lat=${1:-42.3314}
    lon=${2:--83.0458}
    zoom=${3:-14}
    "$build/osgearth_vector_probe" --pack "$EARTHFORGE_MAP_PACK" "$lat" "$lon" "$zoom"
    viewer+=(--map-pack "$EARTHFORGE_MAP_PACK")
fi
viewer+=(--latitude "$lat" --longitude "$lon" --zoom "$zoom")
if [[ ${EARTHFORGE_ROAD_AUDIT:-0} != 1 ]]; then
    exec "$build/earthforge-viewer" --backend osgearth "${viewer[@]}"
fi

export EARTHFORGE_ROAD_STATS=1
seconds=${EARTHFORGE_CASE_SECONDS:-25}
for mode in off major all small cascade; do
    unset OSGEARTH_USE_CASCADE_DRAPING OSGEARTH_OVERLAY_TEXTURE_SIZE
    export EARTHFORGE_ROADS=all
    case "$mode" in
        off|major) export EARTHFORGE_ROADS="$mode" ;;
        small) export OSGEARTH_OVERLAY_TEXTURE_SIZE=1024 ;;
        cascade) export OSGEARTH_USE_CASCADE_DRAPING=1 ;;
    esac
    echo "===== EF-R02d case=$mode seconds=$seconds ====="
    python3 scripts/runEarthForgeUi.py "${viewer[@]}" --benchmark --seconds "$seconds"
done
