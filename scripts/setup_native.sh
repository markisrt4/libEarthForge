#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
if [[ $# == 1 && $1 == --googletest ]]; then
    exec bash "$(dirname "${BASH_SOURCE[0]}")/setup_host.sh" --googletest
fi
python=python3
if [[ -n ${EARTHFORGE_SDK_PYTHON:-} ]]; then
    python="$EARTHFORGE_SDK_PYTHON"
elif [[ -n ${PREFIX:-} && -x "$PREFIX/bin/python3" && -n ${TERMUX_VERSION:-} ]]; then
    python="$PREFIX/bin/python3"
fi
if [[ ${1:-} == --mathforge ]]; then
    shift
    exec "$python" -I "$(dirname "${BASH_SOURCE[0]}")/sdk/mathforge.py" "$@"
fi
exec "$python" -I "$(dirname "${BASH_SOURCE[0]}")/sdk.py" "$@"
