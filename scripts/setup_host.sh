#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

usage() {
    printf '%s\n' 'Usage: scripts/setup_host.sh [--core] [--extended] [--navigation] [--maplibre] [--osgearth] [--cesium] [--quality] [--all] [--print]'
}
packages=(build-essential cmake git pkg-config)
extended=0 navigation=0 maplibre=0 globe=0 quality=0 print_only=0
if (( $# == 0 )); then extended=1; navigation=1; quality=1; fi
for arg in "$@"; do
    case "$arg" in
        --core) ;;
        --extended) extended=1 ;;
        --navigation) navigation=1 ;;
        --maplibre) maplibre=1; extended=1 ;;
        --osgearth|--cesium) globe=1 ;;
        --quality) quality=1 ;;
        --all) extended=1; navigation=1; maplibre=1; globe=1; quality=1 ;;
        --print) print_only=1 ;;
        --help|-h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if (( extended )); then packages+=(nlohmann-json3-dev); fi
if (( navigation )); then packages+=(python3-dev python3-venv pybind11-dev); fi
if (( quality )); then packages+=(doxygen graphviz); fi
if (( maplibre || globe )); then
    packages+=(libgl1-mesa-dev libegl1-mesa-dev libx11-dev)
fi
if (( maplibre )); then
    packages+=(ninja-build libglfw3-dev libcurl4-openssl-dev libpng-dev libjpeg-dev)
fi
if (( globe )); then
    packages+=(libopenscenegraph-dev libgdal-dev libproj-dev libcurl4-openssl-dev)
fi
mapfile -t packages < <(printf '%s\n' "${packages[@]}" | sort -u)
printf 'Host packages:\n'
printf '  %s\n' "${packages[@]}"
if (( print_only )); then exit 0; fi
if ! command -v apt-get >/dev/null || [[ -n "${TERMUX_VERSION:-}" || "${PREFIX:-}" == */com.termux/files/usr ]]; then
    printf 'This installer supports Debian/Ubuntu hosts, not native Termux.\n' >&2
    exit 1
fi
apt=(apt-get)
if (( EUID != 0 )); then apt=(sudo apt-get); fi
"${apt[@]}" update
"${apt[@]}" install -y --no-install-recommends "${packages[@]}"
if (( navigation )); then
    if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 12))'; then
        printf 'Navigation requires Python 3.12+ and matching development headers.\n' >&2
        exit 1
    fi
    printf 'Install libNavigationForge into the selected Python environment separately.\n'
fi
if (( maplibre )); then
    printf 'MapLibre requires a parent project providing the mbgl-core target.\n'
fi
if (( globe )); then
    printf 'Supply compatible osgEarth or Cesium Native SDKs separately via CMAKE_PREFIX_PATH.\n'
fi
printf 'Host package setup complete.\n'
