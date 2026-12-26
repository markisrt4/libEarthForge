#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
preset="${1:-navigation}"
if (( $# > 1 )); then
    echo "Usage: bash scripts/validate_local.sh [navigation|extended|core]" >&2
    exit 2
fi
case "$preset" in
    navigation|extended|core) ;;
    *) echo "Unknown local preset: $preset" >&2; exit 2 ;;
esac
args=("-DEARTHFORGE_ORC_SOURCE=${EARTHFORGE_ORC_SOURCE:-}")
if [[ "$preset" == navigation ]]; then
    python="${EARTHFORGE_VENV:-$PWD/.venv}/bin/python"
    if [[ ! -x "$python" ]]; then
        echo "Run scripts/setup_venv.sh explicitly before navigation validation." >&2
        exit 2
    fi
    args+=("-DPython3_EXECUTABLE=$python")
fi
jobs=()
BUILD_JOBS="${EARTHFORGE_BUILD_JOBS:-${BUILD_JOBS:-}}"
if [[ -n "${BUILD_JOBS:-}" ]]; then
    [[ "$BUILD_JOBS" =~ ^[1-9][0-9]*$ ]] || { echo "BUILD_JOBS must be positive" >&2; exit 2; }
    jobs+=(--parallel "$BUILD_JOBS")
fi
cmake --preset "$preset" "${args[@]}"
cmake --build --preset "$preset" "${jobs[@]}"
ctest --preset "$preset" --output-on-failure --no-tests=error
