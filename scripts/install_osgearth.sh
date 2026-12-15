#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
source "$(dirname "${BASH_SOURCE[0]}")/native_sdk.sh"
prepare_sdk osgearth gwaldron/osgearth "$OSGEARTH_REV"
install_sdk -DOSGEARTH_BUILD_TOOLS=OFF -DOSGEARTH_BUILD_EXAMPLES=OFF \
    -DOSGEARTH_BUILD_IMGUI_NODEKIT=OFF -DOSGEARTH_BUILD_TESTS=OFF -DOSGEARTH_BUILD_DOCS=OFF
[[ -f "$prefix/include/osgEarth/MapNode" && -n "$(find "$prefix" -name 'libosgEarth.so*' -print -quit)" ]] ||
    die "osgEarth shared library or headers missing"
publish_sdk osgearth "$prefix"
