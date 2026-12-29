# Host setup

See [native test provisioning](googletest.md) for the test-only archive and offline cache.

Use [container provisioning](native-infrastructure.md) by default. These optional
host instructions require prior explicit approval for every system change.
Ubuntu 24.04 is the baseline. The scripts support apt-based Debian and Ubuntu
hosts with matching tool versions. For native Termux and local Linux SDKs see [native qualification](native-qualification.md).
Run from the repository root. Review the package list before provisioning.

```bash
scripts/setup-host.sh --print
scripts/setup-host.sh --install
scripts/setup-quality.sh
```

The default host selection includes C++ tools and extended and quality prerequisites.
Use `--core` for a minimal installation. Combine `--extended`, `--python-bindings`,
`--maplibre`, `--osgearth`, `--cesium` and `--quality` as needed. Use
`--all --print` to inspect all groups. Without --install every profile is a plan only. Only approved host installation invokes sudo.
The graphics groups supply SDL2 and OS prerequisites. The [viewer guide](viewer.md)
covers SDK provisioning at the revisions in [dependencies.env](../dependencies.env).
Application configuration never fetches an SDK.
Native OpenSceneGraph uses the locked source revision. The container uses distribution OpenSceneGraph. Apt resolves
distribution security revisions and CMake accepts compatible packages.

## Native mathematics and optional Python bindings

Provision the [MathForge SDK](mathforge-sdk.md) explicitly before selecting the
mathforge or viewer presets. Native viewers do not embed Python.
Python is used for provisioning and build tooling. Optional binding development
can use `scripts/setup-venv.sh` with `EARTHFORGE_VENV` or the default `.venv`.

## Quality environment

Use `scripts/setup-quality.sh` for the standalone Forge CI 0.12.5 bootstrap
and `ci/forge` to invoke its project-local CLI. The native image uses
`scripts/install-forge-ci.sh` (the `install_forge_ci.sh` implementation)
and the exact 0.11.1 wheel and checksum in `dependencies.env`.
These are separate setup paths. Avoid installing both into the same environment.
See the [policy activation gates](validation.md#forge-ci).
