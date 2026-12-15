#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
source "$(dirname "${BASH_SOURCE[0]}")/../native_sdk.sh"
prepare_sdk cesium CesiumGS/cesium-native "$CESIUM_REV"
export VCPKG_ROOT="$root/vcpkg-$VCPKG_REV"
checkout_sdk "$VCPKG_ROOT" microsoft/vcpkg "$VCPKG_REV"
if [[ ! -x "$VCPKG_ROOT/vcpkg" ]]; then "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics; fi
case "$(uname -m)" in
    x86_64) triplet=x64-linux ;;
    aarch64) triplet=arm64-linux ;;
    *) die "Cesium provisioning supports Linux x86_64 and aarch64" ;;
esac
export VCPKG_MAX_CONCURRENCY="$jobs"
install_sdk -DCESIUM_USE_EZVCPKG=OFF -DCESIUM_TESTS_ENABLED=OFF \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
    -DVCPKG_TARGET_TRIPLET="$triplet" -DVCPKG_MANIFEST_MODE=ON
[[ -s "$prefix/share/cesium-native/cmake/cesium-nativeConfig.cmake" &&
   -s "$prefix/lib/libCesiumGeospatial.a" ]] || die "Missing CesiumGeospatial or package configuration"
cp -a "$build/vcpkg_installed/$triplet" /out/deps
collect_notices
