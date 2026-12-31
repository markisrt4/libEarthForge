# Host setup

See [native test provisioning](googletest.md) for the test-only archive and offline cache.

Use [container provisioning](native-infrastructure.md) by default. These optional
host instructions require prior explicit approval for every system change.
Ubuntu 24.04 is the baseline. The scripts support apt-based Debian and Ubuntu
hosts with matching tool versions. For native Termux and local Linux SDKs see [native qualification](native-qualification.md).
Run from the repository root. Review the package list before provisioning.

```bash
scripts/setup_host.sh --print
scripts/setup_host.sh --install
scripts/setup_venv.sh
scripts/install_forge_ci.sh
```

The default host selection includes C++ tools, JSON, navigation and quality.
Use `--core` for a minimal installation. Combine `--extended`, `--navigation`,
`--maplibre`, `--osgearth`, `--cesium` and `--quality` as needed. Use
`--all --print` to inspect all groups. Without --install every profile is a plan only. Only approved host installation invokes sudo.
The graphics groups supply SDL2 and OS prerequisites. The [viewer guide](viewer.md)
covers SDK provisioning at the revisions in [dependencies.env](../dependencies.env).
Application configuration never fetches an SDK.
Native OpenSceneGraph uses the locked source revision. The container uses distribution OpenSceneGraph. Apt resolves
distribution security revisions and CMake accepts compatible packages.

## Navigation environment

Set PYTHON to the path of a Python 3.12+ interpreter with corresponding
development headers. The setup script creates .venv, or EARTHFORGE_VENV
when set, and installs pinned pybind11 and libNavigationForge. Use a dedicated
environment. The script reuses an existing venv and refreshes the pinned navigation package even if its release number is unchanged.

Navigation configuration selects an explicit Python3_EXECUTABLE, then
EARTHFORGE_VENV, the repository .venv, the active environment, or CMake's
interpreter search. The selected interpreter must import all required functions
in isolated mode. A PYTHONPATH-only installation is insufficient. After moving
an environment reconfigure with the new Python3_EXECUTABLE. CMake embeds that
absolute executable path without resolving the venv symlink. An explicit cached
override takes precedence until cleared with `-UPython3_EXECUTABLE`. Changing
the selection invalidates internal interpreter and pybind11 discovery results.
Use `cmake --fresh --preset navigation` for a rebuilt interpreter at the same path.

Initialize NavigationRuntime on the host main thread. Check its returned
pointer and diagnostic before enabling navigation. One owner must outlive
all callers. The owner releases the GIL after startup and reacquires it at
shutdown on the creating thread. Stop all callers before shutdown. If Python
is already running the bridge borrows it and the host manages its GIL and
shutdown. Python failures become C++ diagnostics. A failed prediction holds
the latest fix and sets VehicleMotion::degraded. A failed pan leaves the view
unchanged. An unavailable flight projection returns navigation_unavailable.

## Quality environment

The independent `.venv-quality` environment uses the verified Forge CI release
pinned in [`ci/forge.lock`](../ci/forge.lock). The managed installer supports
native repositories without Python project metadata. Select the base interpreter
with `QUALITY_PYTHON`; the managed environment path is fixed. Ensure `python`
is available on PATH. Set `FORGE_CI_REGISTER_COMMANDS=0` before running the
installer to disable user-local command registration, as in container provisioning.
Use `source .venv-quality/bin/activate` for the [validation steps](validation.md).
