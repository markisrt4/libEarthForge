#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
declare -A selected=()
host=1
venv=1
for option in "$@"; do
    case "$option" in
        --maplibre|--osgearth|--cesium) selected[${option#--}]=1 ;;
        --all) selected=([maplibre]=1 [osgearth]=1 [cesium]=1) ;;
        --skip-host) host=0 ;;
        --skip-venv) venv=0 ;;
        *) echo "Unexpected option: $option" >&2; exit 2 ;;
    esac
done
profiles=()
for name in maplibre osgearth cesium; do
    if [[ -n "${selected[$name]:-}" ]]; then profiles+=("--$name"); fi
done
(( ${#profiles[@]} )) || { echo "Select --maplibre, --osgearth, --cesium or --all" >&2; exit 2; }
if (( host )); then "$here/setup_host.sh" --navigation "${profiles[@]}"; fi
if (( venv )); then "$here/setup_venv.sh"; fi
for profile in "${profiles[@]}"; do "$here/install_${profile#--}.sh"; done
