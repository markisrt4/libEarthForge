#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Native equivalent of libNavigationForge's release bootstrap. No Python project metadata required.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
source dependencies.env
unset PYTHONHOME PYTHONPATH
repo="${FORGE_CI_DIST_REPOSITORY:-markisrt4/forge-ci-dist}"
[[ "$repo" =~ ^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$ ]] || exit 2
artifact_dir="$(mktemp -d)"
trap 'rm -rf "$artifact_dir"' EXIT
wheel="forge_ci-$FORGE_CI_VERSION-py3-none-any.whl"
base="https://github.com/$repo/releases/download/v$FORGE_CI_VERSION"
for asset in "$wheel" SHA256SUMS; do
    curl --fail --silent --show-error --location --retry 3 "$base/$asset" -o "$artifact_dir/$asset"
done
(
    cd "$artifact_dir"
    grep -Fx "$FORGE_CI_SHA256  $wheel" SHA256SUMS | sha256sum -c -
)
quality="${EARTHFORGE_QUALITY_VENV:-$PWD/.venv-quality}"
if [[ -L "$quality" || ( -e "$quality" && ! -f "$quality"/pyvenv.cfg ) ]]; then
    echo "Invalid quality environment" >&2
    exit 2
fi
if [[ ! -e "$quality" ]]; then "${PYTHON:-python3}" -m venv "$quality"; fi
"$quality"/bin/python -I -m pip install --require-virtualenv --no-deps \
    "packaging==$PACKAGING_VERSION" "$artifact_dir/$wheel"
"$quality"/bin/python -I -c 'from forge_ci.cli import main'
echo "Activate with source $quality/bin/activate"
