#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Shared installer internals. All paths under the SDK root are installer-owned.
set -Eeuo pipefail
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$repo/dependencies.env"
trap 'echo "SDK setup failed in ${BASH_SOURCE[0]##*/} at line $LINENO: $BASH_COMMAND" >&2' ERR
die() { echo "$*" >&2; exit 1; }
root="$(realpath -m "${EARTHFORGE_SDK_ROOT:-$repo/.sdk}")"
jobs="${BUILD_JOBS:-2}"
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || die "BUILD_JOBS must be a positive integer"
for tool in git cmake ninja; do
    command -v "$tool" >/dev/null || die "Missing $tool. Run scripts/setup_host.sh for the selected backend."
done
version="$(cmake --version | head -n 1)"
version="${version##* }"
dpkg --compare-versions "$version" ge 3.25 || die "Native provisioning requires CMake 3.25+"
mkdir -p "$root"
checkout_sdk() {
    local dir="$1" slug="$2" rev="$3"
    if [[ ! -e "$dir/.git" ]]; then
        mkdir -p "$dir"
        [[ -z "$(ls -A "$dir")" ]] || die "Nonempty unmanaged directory: $dir"
        git init -q "$dir"
        git -C "$dir" remote add origin "https://github.com/$slug.git"
    fi
    if ! git -C "$dir" rev-parse --verify HEAD >/dev/null 2>&1; then
        git -C "$dir" fetch --depth 1 origin "$rev"
        git -C "$dir" checkout --detach "$rev"
    fi
    [[ "$(git -C "$dir" rev-parse HEAD)" == "$rev" ]] || die "Unexpected revision in $dir"
    git -C "$dir" diff --quiet HEAD --ignore-submodules || die "Tracked SDK sources modified in $dir"
    git -C "$dir" submodule update --init --recursive
    git -C "$dir" diff --quiet HEAD || die "Modified submodule in $dir"
}
prepare_sdk() {
    base="$root/$1-$3"
    src="$base/source"
    build="$base/build"
    prefix="$base/prefix"
    checkout_sdk "$src" "$2" "$3"
}
install_sdk() {
    cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" "$@"
    cmake --build "$build" --parallel "$jobs"
    cmake --install "$build"
}
publish_sdk() {
    local name="$1"
    shift
    for path in "$@"; do
        [[ -d "$path" && "$path" != *';'* && "$path" != *$'\n'* ]] || die "Invalid SDK path: $path"
    done
    local staging
    staging="$(mktemp -d "$root/.$name.XXXXXX")" || return 1
    printf '%s\n' "$@" > "$staging/$name.paths" || return 1
    EARTHFORGE_SDK_ROOT="$staging" cmake --fresh -S "$repo/cmake/sdk-probe" \
        -B "$root/probe-$name" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBACKEND="$name" || return 1
    mv "$staging/$name.paths" "$root/$name.paths" || return 1
    rmdir "$staging"
    echo "$name ready under $root"
}
