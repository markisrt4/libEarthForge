#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
if (( $# )) && [[ $# != 1 || ( "$1" != --consumer && "$1" != --host-only ) ]]; then
    echo "Expected --consumer, --host-only or no arguments" >&2
    exit 2
fi
pin=$(python -I - <<'PYTHON'
import re, tomllib
with open("ci/forge.lock", "rb") as stream:
    pin = tomllib.load(stream)
for key, pattern in (("version", r"\d+\.\d+\.\d+"),
                     ("repository", r"[A-Za-z0-9-]+/[A-Za-z0-9_][A-Za-z0-9_.-]*"),
                     ("manifest", "[0-9a-f]{64}")):
    if not re.fullmatch(pattern, pin[key]):
        raise SystemExit("Invalid ci/forge.lock " + key)
modern = int(tuple(map(int, pin["version"].split("."))) >= (0, 12, 11))
print(pin["version"], pin["repository"], pin["manifest"], modern)
PYTHON
)
read -r version FORGE_CI_DIST_REPOSITORY FORGE_CI_MANIFEST_SHA256 modern <<< "$pin"
export FORGE_CI_DIST_REPOSITORY FORGE_CI_MANIFEST_SHA256
base="https://github.com/$FORGE_CI_DIST_REPOSITORY/releases/download/v$version"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
for file in bootstrap_quality.sh SHA256SUMS; do
    if [[ -n "${FORGE_CI_OFFLINE:-}" ]]; then
        [[ -d "$FORGE_CI_OFFLINE" && ! -L "$FORGE_CI_OFFLINE" ]]
        [[ -f "$FORGE_CI_OFFLINE/$file" && ! -L "$FORGE_CI_OFFLINE/$file" ]]
        cp -- "$FORGE_CI_OFFLINE/$file" "$work/$file"
        continue
    fi
    curl -q -fsSL --proto '=https' --proto-redir '=https' "$base/$file" -o "$work/$file"
done
(
    cd "$work"
    echo "$FORGE_CI_MANIFEST_SHA256  SHA256SUMS" | sha256sum -c -
    grep -E '^[0-9a-f]{64}  bootstrap_quality[.]sh$' SHA256SUMS | sha256sum -c -
)
if [[ "$modern" == 0 && "${1:-}" == --consumer && $# == 1 ]]; then
    bash "$work/bootstrap_quality.sh" "$version" "$PWD"
    ci/forge consumer-setup
else
    bash "$work/bootstrap_quality.sh" "$version" "$PWD" "$@"
fi
