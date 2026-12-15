#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
source dependencies.env
unset PYTHONHOME PYTHONPATH
python_bin="${PYTHON:-python3}"
venv="${EARTHFORGE_VENV:-$PWD/.venv}"
if [[ -L "$venv" || ( -e "$venv" && ! -f "$venv/pyvenv.cfg" ) ]]; then
    echo "Expected an independent virtual environment directory" >&2
    exit 2
fi
"$python_bin" -I -c 'import sys; sys.exit(0 if sys.version_info >= (3,12) else "Python 3.12+ required")'
if [[ ! -e "$venv" ]]; then "$python_bin" -m venv "$venv"; fi
python_bin="$venv/bin/python"
"$python_bin" -I -c 'import sys; sys.exit(0 if sys.prefix != sys.base_prefix and sys.version_info >= (3,12) else "Invalid navigation environment")'
export PIP_REQUIRE_VIRTUALENV=1
"$python_bin" -I -m pip install "setuptools==$SETUPTOOLS_VERSION" "wheel==$WHEEL_VERSION" \
    "packaging==$PACKAGING_VERSION" "pybind11==$PYBIND11_VERSION"
"$python_bin" -I -m pip install --force-reinstall --no-build-isolation --no-deps \
    "libNavigationForge @ git+https://github.com/markisrt4/libNavigationForge.git@$NAVIGATION_REV"
"$python_bin" -I -c 'import navigationforge.camera, navigationforge.geospatial, pybind11'
"$python_bin" -I -m pip check
echo "Navigation environment ready. Select it with EARTHFORGE_VENV or activate it before configuration."
