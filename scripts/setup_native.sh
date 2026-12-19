#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
python=python3
if [[ -n ${PREFIX:-} && -x "$PREFIX/bin/python3" && -n ${TERMUX_VERSION:-} ]]; then
    python="$PREFIX/bin/python3"
fi
exec "$python" -I "$(dirname "${BASH_SOURCE[0]}")/sdk.py" "$@"
