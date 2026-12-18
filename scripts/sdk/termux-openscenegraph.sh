#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -Eeuo pipefail
: "${FORGE_BUILD_STAGE:?Run setup_native.sh}"
: "${FORGE_NATIVE_WORK:?Run setup_native.sh}"
: "${PREFIX:?Termux required}"
rev=a827840baf0786d72e11ac16d5338a4ee25779db
jobs="${BUILD_JOBS:-2}"
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || exit 2
src="$FORGE_NATIVE_WORK/source"
build="$FORGE_NATIVE_WORK/build"
prefix="$FORGE_BUILD_STAGE/prefix"
if [[ ! -d "$src/.git" ]]; then
    git init "$src"
    git -C "$src" remote add origin https://github.com/openscenegraph/OpenSceneGraph.git
fi
if ! git -C "$src" rev-parse --verify HEAD >/dev/null 2>&1; then
    git -C "$src" fetch --depth 1 origin "$rev"
    git -C "$src" checkout --detach "$rev"
fi
[[ "$(git -C "$src" rev-parse HEAD)" == "$rev" ]]
# Restore only the reviewed compatibility edit before checking the pinned tree.
header=src/osgUtil/tristripper/include/detail/graph_array.h
python3 - "$src" "$header" <<'PY'
import pathlib
import subprocess
import sys
root, name = sys.argv[1:]
path = pathlib.Path(root) / name
original = subprocess.check_output(["git", "-C", root, "show", "HEAD:" + name])
old = b"std::mem_fun_ref(&graph_array<N>::node::unmark)"
new = b"std::mem_fn(&graph_array<N>::node::unmark)"
if original.count(old) != 1:
    raise SystemExit("Unexpected OpenSceneGraph compatibility patch context")
patched = original.replace(old, new)
if path.read_bytes() not in (original, patched):
    raise SystemExit("Unexpected local changes in triangle stripper header")
path.write_bytes(original)
PY
git -C "$src" diff --quiet HEAD
python3 - "$src/$header" <<'PY'
import pathlib
import sys
path = pathlib.Path(sys.argv[1])
path.write_bytes(path.read_bytes().replace(
    b"std::mem_fun_ref(&graph_array<N>::node::unmark)",
    b"std::mem_fn(&graph_array<N>::node::unmark)"))
PY
launcher=()
if command -v ccache >/dev/null; then
    export CCACHE_DIR="${CCACHE_DIR:-$FORGE_NATIVE_WORK/ccache}"
    launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
cmake -S "$src" -B "$build" -G Ninja \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DCMAKE_INSTALL_RPATH='$ORIGIN' -DBUILD_OSG_APPLICATIONS=OFF \
    -DBUILD_OSG_EXAMPLES=OFF -DBUILD_OSG_PLUGINS=OFF \
    -DDYNAMIC_OPENSCENEGRAPH=ON -DOSG_GL_PROFILE=GL2 \
    -DOSG_WINDOWING_SYSTEM=X11 "${launcher[@]}"
cmake --build "$build" --parallel "$jobs"
cmake --install "$build"
mkdir -p "$FORGE_BUILD_STAGE/licenses"
cp "$src/LICENSE.txt" "$FORGE_BUILD_STAGE/licenses/"
