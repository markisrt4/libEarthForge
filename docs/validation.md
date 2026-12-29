# Maintainer validation

Use the checkout containing the migration commits on feature/geographic-integration.
If synchronizing a separate clone, stop when a merge is in progress. The
following commands assume the commits are already present locally or published
to that branch. A fetch cannot retrieve unpublished commits.

```bash
if git rev-parse -q --verify MERGE_HEAD; then
    echo "Resolve the current merge before synchronizing."
else
    git fetch origin &&
    git switch feature/geographic-integration &&
    git pull --ff-only &&
    git log -1 --oneline
fi
```

See the [GoogleTest inventory and offline setup](googletest.md) before configuring locally.

## Container jobs

After synchronizing, run the same isolated jobs used by the workflow.
Parity requires the pinned ORC reference under build/orc-reference.
The optional backend jobs use native Linux runners of each architecture.

```bash
python3 -IB tests/sdk_lifecycle.py
python3 -IB tests/mathforge_container_lifecycle.py
python3 -I scripts/native_job.py quality
python3 -I scripts/native_job.py asan
python3 -I scripts/native_job.py ubsan
python3 -I scripts/native_job.py parity
python3 -I scripts/native_job.py quality --backend maplibre
```

## Portable builds

Use CMake 3.20+, Unix Makefiles and a C++20 compiler. The presets have separate
build trees. Each optional adapter can also be enabled independently at
configuration time. No packages are installed or downloaded by these options.

| Preset | Enabled adapter options | Additional requirements | Registered tests |
|---|---|---|---|
| core | None | Verified MathForge SDK | Configuration dependent |
| extended | EARTHFORGE_ENABLE_GEOJSON, EARTHFORGE_ENABLE_ORC | Core requirements and nlohmann_json 3.10+ | Configuration dependent |
| mathforge | Compatibility alias for extended | Same as extended | Configuration dependent |

Additional presets use the same configure, build and test names. release builds
the core in Release. geojson and orc select single adapters. maplibre, osgearth
and cesium enable each native SDK and its benchmark in Release. all combines
the three SDKs, MathForge, both JSON adapters and benchmarks. The [viewer presets](viewer.md) select the interactive executable.
The asan and ubsan presets instrument the extended configuration separately
with frame pointers and fatal sanitizer findings. Both run in the PR workflow.

Routine local validation uses the comprehensive mathforge preset once. Run
`scripts/earthforge-sdk --mathforge` explicitly if its SDK is missing; validation
never installs packages. Use `bash scripts/validate-local.sh` (or pass `extended`
or `core` explicitly). `EARTHFORGE_BUILD_JOBS` overrides `BUILD_JOBS` and the preset default.
Build trees are incremental; use `--fresh` only for recovery or certification.
CMake uses ccache when available unless disabled with `-DEARTHFORGE_USE_CCACHE=OFF`
or a compiler launcher is explicitly selected. MathForge requires a verified SDK matching the active compiler and flags.

Hosted certification retains separate core, extended, release and sanitizer
jobs. Forge CI validates the MathForge-enabled build; the parity job builds
and executes only the additional ORC parity target.

For an explicitly selected configuration, set the preset name in the first line.

```bash
preset=core
cmake --preset "$preset" &&
cmake --build --preset "$preset" &&
ctest --preset "$preset" --no-tests=error
```

To include the additional parity test, point the mathforge preset at an existing
read-only OpenRoadCode checkout at 122937cd44fd3a5790bb4cb313849ae3f0bcd5c8.
The motion fixture compares both implementations at identical frame times,
including the dateline, heading wrap and loss, high latitude, retargeting, snap, prediction cutoff and cached fixes.

```bash
cmake --preset mathforge -DEARTHFORGE_ORC_SOURCE="$ORC_SOURCE" &&
cmake --build --preset mathforge &&
ctest --preset mathforge --no-tests=error
```

The motion fixture uses native MathForge; no embedded interpreter is required.
Native graphics and hardware benchmarks are separate manual workloads.
See [native setup](native-backends.md).

## Forge CI

The integration branch awaits qualification. Results recorded for either
parent describe only that revision. Repeat installed consumer relocation
and corruption rejection, asset cache and publication checks, launcher
coverage, and native rendering on Linux and Termux. Exercise the graphics
backends and hardware benchmarks separately.

The host bootstrap (`scripts/setup-quality.sh`) retains 0.12.5.
The offline native workflow uses the image built with the checksum-pinned
0.11.1 installer in `dependencies.env`. The active `forge-ci.toml` selects
C++. Keep `ci/forge-ci-mixed.toml` staged until the host and container
toolchains, builder wheel contents, installed CLI, Python dependencies and
strict diagnostics have been qualified together. Reconcile the formatting
of the two [recipe-hashed globe scripts](native-infrastructure.md) during
an approved SDK recipe transition. Do not bypass receipt checks.


Use Forge CI with native C++ support, CMake 3.24+, GCC, Clang, Make, clang-format,
clang-tidy, CTest and Doxygen. The configuration uses separate Debug builds
under build/forge-ci. Formatting covers tracked C++ sources in include, src,
apps and tests. Analysis uses the compilation database for this build.
Manual parity jobs exercise native motion with the pinned ORC reference. It uses read-only repository permissions. The optional native workflow dispatch input also provisions each SDK
in its own job and runs Forge CI with that adapter, benchmark and viewer.
Hardware and on-screen validation remain manual.

```bash
export EARTHFORGE_CI_OPTIONAL=1
ci/forge doctor
ci/forge validate
```

The native validation command covers formatting, compilation, analysis, tests
and strict documentation checks. For maintainer-approved formatting changes
use ci/forge format and review the diff. Nomenclature auditing belongs to
Forge CI. Doxygen HTML is generated under build/doxygen/html. Record the
commit, tool versions, actual output and exit status for each run. The test
counts above describe registrations only.

## Synthetic geographic fixtures

The shared ASCII table in `tests/fixtures/locations.txt` gives a case ID,
WGS84 longitude and latitude in radians, then expected Web Mercator XYZ
level, column and north-origin row. East and south edges belong to the next
tile. Both representations of the antimeridian select column zero.
Keep expected keys literal and add rows for new cases.

| Consumer | Reusable fixtures |
| --- | --- |
| C++ unit tests | `tests/fixtures/locations.hpp` loads the table. Sibling vector and boundary headers supply MVT bytes and GeoJSON documents. Terrain and building writers populate caller-owned directories. |
| Asset builder pytest | `tools/asset_builder/tests/conftest.py` provides each location and a temporary checksummed imagery pack. Existing square, boundary and source index files stay under the builder's test fixtures. |
| JavaScript | `tests/fixtures/locations.mjs` exports fresh records. Run `node --test tests/fixtures/locations.test.mjs` with an existing Node installation. |
| Native motion | `tests/fixtures/motion.hpp` holds independent single-sample references. The unit test also checks heading wrap. Live ORC comparison remains separate. |

Run `python3 -m pytest -q tools/asset_builder/tests tests/test_acceptance.py tests/test_viewer_launcher.py tests/python/test_launcher_location.py` offline. To include a
local schema 1 imagery pack, set `EARTHFORGE_TEST_IMAGERY` to its directory.
The local validation script clears cached ORC paths by default. Set
`EARTHFORGE_ORC_SOURCE` for motion parity or select the manual workflow's
`parity` input for the pinned checkout.
