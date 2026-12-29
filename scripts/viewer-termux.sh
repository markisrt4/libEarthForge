#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
exec python3 "$(dirname "${BASH_SOURCE[0]}")/earthforge-ui" --maplibre "$@"
