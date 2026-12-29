#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
exec "$(dirname "${BASH_SOURCE[0]}")/earthforge-sdk" --osgearth "$@"
