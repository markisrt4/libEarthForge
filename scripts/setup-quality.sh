#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
version=0.12.4
export FORGE_CI_DIST_REPOSITORY="${FORGE_CI_DIST_REPOSITORY:-markisrt4/forge-ci-dist}"
[[ "$FORGE_CI_DIST_REPOSITORY" =~ ^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$ ]]
artifact_dir="$(mktemp -d "${TMPDIR:-/tmp}/earthforge-quality.XXXXXX")"
trap 'rm -rf "$artifact_dir"' EXIT
base="https://github.com/$FORGE_CI_DIST_REPOSITORY/releases/download/v$version"
for asset in bootstrap_quality.sh SHA256SUMS; do
    curl -q --proto '=https' --proto-redir '=https' --fail --silent --show-error --location \
        "$base/$asset" --output "$artifact_dir/$asset"
done
(
    cd "$artifact_dir"
    grep -E '^[0-9a-f]{64}  bootstrap_quality[.]sh$' SHA256SUMS | sha256sum -c -
)
bash "$artifact_dir/bootstrap_quality.sh" "$version" "$PWD"
