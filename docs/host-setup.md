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
scripts/install_forge_ci.sh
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
can use `scripts/setup_venv.sh` with `EARTHFORGE_VENV` or the default `.venv`.

## Quality environment

The independent .venv-quality (override with EARTHFORGE_QUALITY_VENV) uses Forge CI 0.10.4. Its installer follows the
Forge distribution convention, checks the wheel against the release SHA256SUMS
and the repository pin, and installs the native CLI directly. The upstream
bootstrap requires pyproject.toml and invokes Python setup-tools, which do not
apply to this native repository. No user-wide command registration occurs.
Use `source .venv-quality/bin/activate` for the [validation steps](validation.md).
