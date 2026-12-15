#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
exec python3 -I "$(dirname "${BASH_SOURCE[0]}")/sdk.py" "$@"
