#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run from the repository root with an existing Linux or Termux SDK and trusted local packs.
set -euo pipefail
archive_cli=0
paths=()
while (( $# )); do
    case "$1" in
        --asset-root|--road-archive|--width|--height)
            [[ $# -ge 2 && -n $2 ]] || { echo "$1 requires a value" >&2; exit 2; }
            [[ $1 != --road-archive ]] || archive_cli=1
            paths+=("$1" "$2")
            shift 2 ;;
        --*) echo "Unknown validation option: $1" >&2; exit 2 ;;
        *) break ;;
    esac
done
unset EARTHFORGE_CI_NATIVE
profile=${EARTHFORGE_CPU_PROFILE:-portable}
osg=$(bash scripts/earthforge-sdk --openscenegraph --profile "$profile" --paths)
earth=$(bash scripts/earthforge-sdk --osgearth --profile "$profile" --paths)
export OSG_LIBRARY_PATH="$osg/lib:$earth/lib${OSG_LIBRARY_PATH:+:$OSG_LIBRARY_PATH}"
export LD_LIBRARY_PATH="$osg/lib:$earth/lib${PREFIX:+:$PREFIX/lib}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
build=build/viewer-osgearth
cmake --preset viewer-osgearth -DEARTHFORGE_CPU_PROFILE="$profile" -DEARTHFORGE_ENABLE_VECTOR_PACK=ON \
    -DEARTHFORGE_BUILD_BENCHMARKS=OFF -DBUILD_TESTING=ON
cmake --build "$build" --parallel 2 --target osgearth_vector_probe vector_pack_test \
    map_pack_test geography_test asset_paths_test earthforge_viewer
"$build/earthforge-osgearth-vector-probe" --fixture
ctest --test-dir "$build" --output-on-failure --no-tests=error \
    -R '^(map_pack|vector_pack|geography|asset_paths)[.]'
viewer=(--native-roads --explore --touch-controls --fixed-size "${paths[@]}")
if [[ $archive_cli == 1 || -v EARTHFORGE_ROAD_ARCHIVE || -z ${EARTHFORGE_MAP_PACK:-} ]]; then
    archive=$("$build/earthforge-viewer" --backend osgearth --print-road-archive "${paths[@]}")
    # Center of north-origin XYZ 14/4412/6061.
    lat=42.334184385939395
    lon=-83.045654296875
    zoom=14
    digest=$(sha256sum -- "$archive")
    revision=${digest%% *}
    dataset=${EARTHFORGE_ROAD_DATASET:-openroadcode}
    credit=${EARTHFORGE_ROAD_CREDIT:-"© OpenStreetMap contributors · ODbL"}
    "$build/earthforge-osgearth-vector-probe" "$archive" "$dataset" "$revision" "$credit" 14 4412 6061
    viewer+=(--road-archive "$archive" --road-dataset "$dataset" --road-revision "$revision"
            --road-credit "$credit")
else
    lat=${1:-42.3314}
    lon=${2:--83.0458}
    zoom=${3:-14}
    "$build/earthforge-osgearth-vector-probe" --pack "$EARTHFORGE_MAP_PACK" "$lat" "$lon" "$zoom"
    viewer+=(--map-pack "$EARTHFORGE_MAP_PACK")
fi
viewer+=(--latitude "$lat" --longitude "$lon" --zoom "$zoom")
if [[ ${EARTHFORGE_ROAD_AUDIT:-0} != 1 ]]; then
    exec scripts/earthforge-ui "${viewer[@]}"
fi

export EARTHFORGE_ROAD_STATS=1
seconds=${EARTHFORGE_CASE_SECONDS:-25}
for mode in off major unbatched batched; do
    unset OSGEARTH_USE_CASCADE_DRAPING OSGEARTH_OVERLAY_TEXTURE_SIZE
    export EARTHFORGE_ROADS=all EARTHFORGE_ROAD_BATCH=0
    case "$mode" in
        off|major) export EARTHFORGE_ROADS="$mode" ;;
        batched) export EARTHFORGE_ROAD_BATCH=1 ;;
    esac
    echo "===== EF-R02f case=$mode seconds=$seconds ====="
    scripts/earthforge-ui "${viewer[@]}" --benchmark --seconds "$seconds"
done
