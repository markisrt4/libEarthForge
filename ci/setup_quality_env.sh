#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
if [[ $# == 1 && ( "$1" == -h || "$1" == --help ) ]]; then
    echo "Usage: bash ci/setup_quality_env.sh"
    exit 0
fi
if (( $# )); then echo "Unexpected setup arguments" >&2; exit 2; fi
exec bash scripts/install_forge_ci.sh --consumer
