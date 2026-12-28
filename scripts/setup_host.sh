#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

provision_googletest() (
    source "$(dirname "${BASH_SOURCE[0]}")/../dependencies.env"
    cache=${EARTHFORGE_TEST_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/earthforge}
    if [[ -n ${FORGE_CONTAINER_PROFILE:-} ]]; then cache=/opt/forge; fi
    archive="$cache/googletest-$GOOGLETEST_VERSION.tar.gz"
    verify() {
        printf '%s  %s\n' "$GOOGLETEST_SHA256" "$1" | sha256sum --check -
    }
    if [[ -f $archive ]]; then
        verify "$archive"
        exit
    fi
    mkdir -p "$cache"
    tmp=$(mktemp "$archive.XXXXXX")
    trap 'rm -f "$tmp"' EXIT
    curl -fsSL --retry 3 "https://codeload.github.com/google/googletest/tar.gz/refs/tags/v$GOOGLETEST_VERSION" -o "$tmp"
    verify "$tmp"
    mv "$tmp" "$archive"
)

if [[ $# == 1 && $1 == --googletest ]]; then
    provision_googletest
    exit
fi

usage() {
    printf "%s\n" "Test sources only: scripts/setup_native.sh --googletest"
    printf '%s\n' 'Usage: scripts/setup_host.sh [--core] [--xinput2] [--extended] [--python-bindings] [--maplibre] [--openscenegraph] [--osgearth] [--cesium] [--quality] [--all] [--print] [--install]'
}
packages=(build-essential cmake git pkg-config ca-certificates curl python3)
touch=0 system_osg=0 extended=0 bindings=0 maplibre=0 globe=0 quality=0 print_only=0 approved=0
if (( $# == 0 )) || [[ $# == 1 && ( $1 == --print || $1 == --install ) ]]; then extended=1; quality=1; fi
for arg in "$@"; do
    case "$arg" in
        --core) ;;
        --xinput2) touch=1 ;;
        --extended) extended=1 ;;
        --python-bindings) bindings=1 ;;
        --maplibre) maplibre=1; extended=1 ;;
        --openscenegraph|--osgearth) globe=1 ;;
        --cesium) globe=1; system_osg=1 ;;
        --quality) quality=1 ;;
        --all) system_osg=1; extended=1; bindings=1; maplibre=1; globe=1; quality=1 ;;
        --print) print_only=1 ;;
        --install) approved=1 ;;
        --help|-h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
termux=0
detector="$(dirname "${BASH_SOURCE[0]}")/sdk/host.py"
if [[ -f "$detector" ]] && command -v python3 >/dev/null; then
    termux="$(python3 -I "$detector")"
elif [[ -n ${PREFIX:-} ]] && command -v pkg >/dev/null; then
    # Bootstrap Termux before Python is installed.
    termux=1
fi
if (( maplibre || globe )); then touch=1; fi
if (( termux )); then
    packages=(clang cmake ninja git pkg-config ca-certificates curl python ccache binutils)
    if (( extended || globe )); then packages+=(nlohmann-json); fi
    if (( quality )); then packages+=(doxygen graphviz); fi
    if (( touch )); then packages+=(libx11 libxi); fi
    if (( touch )); then echo "Termux repository: x11-repo"; fi
    if (( maplibre || globe )); then
        packages+=(mesa mesa-dev libx11 libxinerama libxrandr sdl2 libpng libjpeg-turbo libwebp
                   freetype fontconfig fontconfig-utils libcurl libsqlite zlib)
    fi
    if (( maplibre )); then packages+=(libicu libuv harfbuzz libwayland); fi
    if (( globe )); then
        packages+=(patchelf python-pillow libtiff giflib gdal libgeos proj libprotobuf protobuf libzip glm libxml2 openssl libiconv)
    fi
else
    if (( touch )); then packages+=(libx11-dev libxi-dev); fi
    if (( extended || globe )); then packages+=(nlohmann-json3-dev); fi
    if (( bindings )); then packages+=(python3-dev python3-venv); fi
    if (( quality )); then packages+=(doxygen graphviz clang clang-format clang-tidy libclang-rt-dev python3-venv); fi
    if (( maplibre || globe )); then
        packages+=(libsdl2-dev libopengl-dev libglx-dev libgl-dev libegl-dev libx11-dev libgles-dev libgl1-mesa-dri mesa-utils ninja-build)
    fi
    if (( maplibre )); then
        packages+=(ccache clang ninja-build libglfw3-dev libcurl4-openssl-dev libpng-dev libjpeg-dev libwebp-dev libicu-dev libuv1-dev libsqlite3-dev zlib1g-dev libfreetype-dev libharfbuzz-dev libxrandr-dev libxi-dev libxinerama-dev libxcursor-dev libwayland-dev libxkbcommon-dev)
    fi
    if (( system_osg )) || [[ ${FORGE_CONTAINER_PROFILE:-} == osgearth ]]; then
        packages+=(libopenscenegraph-dev)
    fi
    if (( globe )); then
        packages+=(ccache python3-pil fontconfig python3-venv libxinerama-dev libxrandr-dev libgif-dev libwebp-dev libfreetype-dev fonts-dejavu-core libzip-dev libfontconfig1-dev autoconf autoconf-archive automake libtool nasm bison flex python3 python3-jinja2 libgdal-dev libproj-dev libcurl4-openssl-dev libsqlite3-dev libgeos-dev libglm-dev libssl-dev libpng-dev libjpeg-dev zlib1g-dev libtiff-dev libxml2-dev libprotobuf-dev protobuf-compiler unzip zip tar)
    fi
fi
mapfile -t packages < <(printf '%s\n' "${packages[@]}" | sort -u)
echo 'Test sources: pinned GoogleTest and GoogleMock'
printf 'Host packages:\n'
printf '  %s\n' "${packages[@]}"
if (( print_only || !approved )); then
    echo "Plan only. Explicitly pass --install to approve system package changes."
    exit 0
fi
if (( termux )); then
    apt-get -o APT::Update::Error-Mode=any update
    if (( touch )); then
        apt-get install -y x11-repo
        apt-get -o APT::Update::Error-Mode=any update
    fi
    apt-get install -y "${packages[@]}"
    if (( globe )); then
        "$PREFIX/bin/python3" -I -c 'from PIL import features; assert features.check("libtiff") and features.check("webp")'
    fi
    provision_googletest
    exit 0
fi
if ! command -v apt-get >/dev/null || [[ -n "${TERMUX_VERSION:-}" || "${PREFIX:-}" == */com.termux/files/usr ]]; then
    printf 'Expected Debian-family apt-get or a native Termux pkg environment.\n' >&2
    exit 1
fi
apt=(apt-get)
if (( EUID != 0 )); then apt=(sudo apt-get); fi
"${apt[@]}" -o APT::Update::Error-Mode=any update
"${apt[@]}" install -y --no-install-recommends "${packages[@]}"
if (( bindings )); then
    if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 12))'; then
        printf 'Optional Python bindings require Python 3.12+ and matching development headers.\n' >&2
        exit 1
    fi
    printf 'Run scripts/setup_venv.sh for isolated optional Python bindings dependencies.\n'
fi
if (( maplibre )); then
    printf 'Use scripts/install_maplibre.sh to select a compatible build or provision one.\n'
fi
for package in "${packages[@]}"; do
    [[ "$(dpkg-query -W -f='${Status}' "$package")" == "install ok installed" ]] ||
        { echo "Host dependency missing: $package" >&2; exit 1; }
done
provision_googletest
printf 'Host package setup complete.\n'
