#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
source ../../dependencies.env
source toolchain.lock
ca=()
if [[ -n "${EARTHFORGE_CA_BUNDLE:-}" ]]; then
  ca=(--secret "id=ca,src=$EARTHFORGE_CA_BUNDLE")
fi
docker build "${ca[@]}" --build-arg BASE="$NATIVE_BASE" --build-arg SNAPSHOT="$NATIVE_SNAPSHOT" \
  --build-arg TILEMAKER_COMMIT="$TILEMAKER_COMMIT" -t earthforge-assets:local .
