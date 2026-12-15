# Host setup

On Ubuntu 24.04, run `scripts/setup_host.sh` to install core, JSON, navigation and documentation system packages. Use `--core` for a minimal runner; combine `--extended --navigation --quality` as needed. Optional `--maplibre`, `--osgearth`, `--cesium` install baseline system prerequisites; `--all` selects all package groups. Add `--print` to inspect a selection without installing (use explicit profiles). The script uses apt-get and sudo only when needed. Native Termux is not supported by this installer.

Navigation requires Python 3.12+ with matching development headers, pybind11 and libNavigationForge installed in the selected interpreter environment. Use the existing libNavigationForge installation workflow; the host script does not alter Python environments. Debian releases with older default Python need a separately provisioned compatible interpreter.

MapLibre requires a parent CMake project supplying the configured MapLibre target. osgEarth and Cesium Native require compatible SDKs discoverable by CMake; the script does not download or build these engines. Backend package lists are preliminary until native builds are validated.

Forge CI installation remains separate from OS package setup. No engine versions or external source builds are selected implicitly. Host setup is repeatable via apt; package versions follow the host distribution. The installer has not yet been executed on a target host.
