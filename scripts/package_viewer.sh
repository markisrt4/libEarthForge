#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Called by native_job.py in the offline builder. Assemble a Linux runtime only.
set -euo pipefail
backend="${1:?expected backend}"
case "$backend" in maplibre|osgearth|cesium) ;; *) exit 2 ;; esac
preset="viewer-$backend"
unset EARTHFORGE_CI_NATIVE
cmake --fresh --preset "$preset" -DEARTHFORGE_ENABLE_VECTOR_PACK=ON -DCMAKE_SKIP_RPATH=ON
cmake --build --preset "$preset" --target earthforge_viewer --parallel "${EARTHFORGE_BUILD_JOBS:-${BUILD_JOBS:-2}}"
stage="$(mktemp -d "$PWD/build/.viewer-stage.XXXXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
mkdir -p "$stage"/{bin,lib,share}
cp "build/$preset/earthforge-viewer" "$stage/bin/"
cp -R data/boundaries "$stage/share/"
cp LICENSE docs/OpenRoadCode-LICENSE docs/MathForge-LICENSE "$stage/share/"
mapfile -t provenance < "build/$preset/mathforge-package-provenance.txt"
if [[ "${#provenance[@]}" != 2 || ! "${provenance[1]}" =~ ^[0-9a-f]{64}$ ]]; then
    echo "Invalid configured MathForge provenance" >&2
    exit 1
fi
cp "${provenance[0]}/manifest.json" "$stage/share/mathforge-manifest.json"
(
    cd "$stage/share"
    printf '%s  mathforge-manifest.json\n' "${provenance[1]}" > mathforge-manifest.sha256
    sha256sum -c mathforge-manifest.sha256
)
mkdir -p "$stage/share/sdk-protozero"
cp third_party/protozero/LICENSE* "$stage/share/sdk-protozero/"
paths="$(scripts/earthforge-sdk "--$backend" --paths)"
payload="$(dirname "${paths%%;*}")"
cp -R "$payload/licenses" "$stage/share/sdk-licenses"
cp "$payload/manifest.json" "$stage/share/sdk-manifest.json"
if [[ "$backend" == osgearth ]]; then
    find "$payload/prefix" -name 'libosgEarth.so*' -exec cp -a {} "$stage/lib/" \;
fi
cat > "$stage/earthforge-viewer" <<'LAUNCH'
#!/bin/sh
set -eu
base="$(dirname "$(realpath "$0")")"
export LD_LIBRARY_PATH="$base/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$base/bin/earthforge-viewer" --boundaries "$base/share/boundaries" "$@"
LAUNCH
chmod +x "$stage/earthforge-viewer"
if ! LD_LIBRARY_PATH="$stage/lib" ldd "$stage/bin/earthforge-viewer" > "$stage/dependencies.log" 2>&1; then
    cat "$stage/dependencies.log" >&2
    echo "Runtime dependency inspection failed in $stage" >&2
    exit 1
fi
sed -E 's/ \(0x[0-9a-f]+\)//g; s|/workspace/build/\.viewer-stage\.[^/]+/lib/|lib/|g' "$stage/dependencies.log" > "$stage/share/runtime-libraries.txt"
rm "$stage/dependencies.log"
if grep -Ei 'not found|libpython|navigationforge' "$stage/share/runtime-libraries.txt"; then exit 1; fi
archive="build/$(basename "$payload")-viewer.tar.gz"
tar --sort=name --mtime=@0 --owner=0 --group=0 --exclude=__pycache__ -C "$stage" -czf "$archive" .
sha256sum "$archive" > "$archive.sha256"
