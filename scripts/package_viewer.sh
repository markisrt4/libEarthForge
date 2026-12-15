#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Called by native_job.py in the offline builder. Assemble a Linux runtime only.
set -euo pipefail
backend="${1:?expected backend}"
case "$backend" in maplibre|osgearth|cesium) ;; *) exit 2 ;; esac
preset="viewer-$backend"
unset EARTHFORGE_CI_NATIVE
cmake --fresh --preset "$preset" -DCMAKE_SKIP_RPATH=ON
cmake --build --preset "$preset" --target earthforge-viewer --parallel "${BUILD_JOBS:-2}"
stage="$(mktemp -d)"
mkdir -p "$stage"/{bin,lib,share,python/bin,python/lib/python3.12/site-packages}
cp "build/$preset/earthforge-viewer" "$stage/bin/"
cp -R data/boundaries "$stage/share/"
cp LICENSE docs/OpenRoadCode-LICENSE docs/libNavigationForge-LICENSE "$stage/share/"
cp -R "$EARTHFORGE_VENV/lib/python3.12/site-packages/navigationforge" "$stage/python/lib/python3.12/site-packages/"
printf 'home = /usr/bin\ninclude-system-site-packages = false\n' > "$stage/python/pyvenv.cfg"
ln -s /usr/bin/python3.12 "$stage/python/bin/python"
paths="$(scripts/setup_native.sh "--$backend" --paths)"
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
export EARTHFORGE_RUNTIME_PYTHON="$base/python/bin/python"
export LD_LIBRARY_PATH="$base/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$base/bin/earthforge-viewer" --boundaries "$base/share/boundaries" "$@"
LAUNCH
chmod +x "$stage/earthforge-viewer"
LD_LIBRARY_PATH="$stage/lib" ldd "$stage/bin/earthforge-viewer" |
    sed -E 's/ \(0x[0-9a-f]+\)//g; s|/tmp/[^/]+/lib/|lib/|g' > "$stage/share/runtime-libraries.txt"
if grep -F 'not found' "$stage/share/runtime-libraries.txt"; then exit 1; fi
archive="build/$(basename "$payload")-viewer.tar.gz"
tar --sort=name --mtime=@0 --owner=0 --group=0 --exclude=__pycache__ -C "$stage" -czf "$archive" .
sha256sum "$archive" > "$archive.sha256"
