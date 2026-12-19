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
# Validate all reviewed edits against the pinned source before writing.
python3 - "$src" <<'PY'
import pathlib
import re
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
def git(*args):
    return subprocess.check_output(["git", "-C", str(root), *args])

def replace(data, old, new, count):
    if data.count(old) != count:
        raise SystemExit("Unexpected compatibility patch context")
    return data.replace(old, new)

def header(data, name):
    return data if name in data else name + b"\n" + data

def remove_register(data, count):
    result, actual = re.subn(rb"\bregister[ \t]+", b"", data)
    if actual != count:
        raise SystemExit(f"Unexpected generated parser context: expected {count}, found {actual}")
    return result

edits = {
    "src/osgUtil/tristripper/include/detail/graph_array.h":
        lambda d: replace(d, b"std::mem_fun_ref(&graph_array<N>::node::unmark)",
                          b"std::mem_fn(&graph_array<N>::node::unmark)", 1),
    "src/osgPlugins/cfg/ConfigLexer.cpp": lambda d: remove_register(d, 20),
    "src/osgPlugins/cfg/ConfigParser.cpp": lambda d: remove_register(d, 8),
    "src/osgPlugins/gdal/ReaderWriterGDAL.cpp":
        lambda d: header(replace(d,
            b"std::auto_ptr<GDALDataset> dataset((GDALDataset*)GDALOpen(fileName.c_str(),GA_ReadOnly));",
            b"std::unique_ptr<GDALDataset, decltype(&GDALClose)> dataset((GDALDataset*)GDALOpen(fileName.c_str(),GA_ReadOnly), &GDALClose);",
            2), b"#include <memory>"),
    "src/osgPlugins/obj/obj.cpp":
        lambda d: header(replace(d,
            b"std::not1( std::ptr_fun< int, int >( isspace ) )",
            b"[](unsigned char c) { return !std::isspace(c); }", 2),
            b"#include <cctype>"),
    "CMakeModules/OsgAndroidMacroUtils.cmake":
        lambda d: replace(d, b"install(DIRECTORY 3rdparty/build/gdal/ DESTINATION ./ )",
                          b"install(DIRECTORY 3rdparty/build/gdal/ DESTINATION ./ OPTIONAL)", 1),
}
changed = set(git("diff", "--name-only", "-z", "HEAD").decode().strip("\0").split("\0")) - {""}
if changed - edits.keys() or git("ls-files", "--others", "--exclude-standard", "-z"):
    raise SystemExit("Unexpected local source changes")
pending = []
for name, transform in edits.items():
    path = root / name
    original = git("show", "HEAD:" + name)
    patched = transform(original)
    current = path.read_bytes()
    if current not in (original, patched):
        raise SystemExit("Unexpected local changes: " + name)
    if current != patched:
        pending.append((path, patched))
for path, patched in pending:
    path.write_bytes(patched)
PY
for lib in GL X11 Xinerama Xrandr gdal; do
    test -f "$PREFIX/lib/lib${lib}.so"
done
launcher=()
if command -v ccache >/dev/null; then
    export CCACHE_DIR="${CCACHE_DIR:-$FORGE_NATIVE_WORK/ccache}"
    launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
standard=(-DCMAKE_CXX_STANDARD=17 -DCMAKE_CXX_STANDARD_REQUIRED=ON -DCMAKE_CXX_EXTENSIONS=OFF)
if [[ "${FORGE_ADOPT_WORKSPACE:-0}" == 1 ]]; then
    # The original Termux build used Clang's default GNU C++17 mode.
    # Remove explicit settings introduced by the previous adoption attempt.
    clang++ -dM -E -x c++ /dev/null | grep -Fx '#define __cplusplus 201703L'
    standard=(-U CMAKE_CXX_STANDARD -U CMAKE_CXX_STANDARD_REQUIRED -U CMAKE_CXX_EXTENSIONS)
fi
cmake -S "$src" -B "$build" -G Ninja \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    "${standard[@]}" \
    -DOPENGL_INCLUDE_DIR:PATH="$PREFIX/include" \
    -DOPENGL_gl_LIBRARY:FILEPATH="$PREFIX/lib/libGL.so" \
    -DALL_GL_LIBRARIES:STRING="$PREFIX/lib/libGL.so" \
    -DX11_X11_LIB:FILEPATH="$PREFIX/lib/libX11.so" \
    -DX11_Xinerama_LIB:FILEPATH="$PREFIX/lib/libXinerama.so" \
    -DX11_Xrandr_LIB:FILEPATH="$PREFIX/lib/libXrandr.so" \
    -DGDAL_LIBRARY:FILEPATH="$PREFIX/lib/libgdal.so" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DCMAKE_INSTALL_RPATH='$ORIGIN' -DBUILD_OSG_APPLICATIONS=OFF \
    -DBUILD_OSG_EXAMPLES=OFF \
    -DDYNAMIC_OPENSCENEGRAPH=ON -DOSG_GL_PROFILE=GL2 \
    -DOSG_WINDOWING_SYSTEM=X11 "${launcher[@]}"
if [[ "${FORGE_ADOPT_WORKSPACE:-0}" == 1 ]]; then
    plan="$(ninja -C "$build" -n)"
    printf '%s\n' "$plan" | tail -n 12
    count="$(grep -Ec 'Building (CXX|C) object' <<< "$plan" || true)"
    limit="${FORGE_ADOPT_MAX_COMPILE:-0}"
    [[ "$limit" =~ ^(0|[1-9][0-9]{0,3})$ ]] || exit 2
    printf 'C/C++ compilation operations: %s (limit: %s)\n' "$count" "$limit"
    grep -E 'Building (CXX|C) object' <<< "$plan" | head -n 50 || true
    if (( count > limit )); then
        echo "Adoption exceeds compilation budget; stopping before build" >&2
        exit 1
    fi
fi
cmake --build "$build" --parallel "$jobs"
cmake --install "$build"
mkdir -p "$FORGE_BUILD_STAGE/licenses"
cp "$src/LICENSE.txt" "$FORGE_BUILD_STAGE/licenses/"
