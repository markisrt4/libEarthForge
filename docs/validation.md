# Maintainer validation

Use the checkout containing the migration commits on feature/orc-component-migration.
If synchronizing a separate clone, stop when a merge is in progress. The
following commands assume the commits are already present locally or published
to that branch. A fetch cannot retrieve unpublished commits.

```bash
if git rev-parse -q --verify MERGE_HEAD; then
    echo "Resolve the current merge before synchronizing."
else
    git fetch origin &&
    git switch feature/orc-component-migration &&
    git pull --ff-only &&
    git log -1 --oneline
fi
```

## Portable builds

Use CMake 3.20+, Unix Makefiles and a C++20 compiler. The presets have separate
build trees. Each optional adapter can also be enabled independently at
configuration time. No packages are installed or downloaded by these options.

| Preset | Enabled adapter options | Additional requirements | Registered tests |
|---|---|---|---|
| core | None | None | 8 |
| extended | EARTHFORGE_ENABLE_GEOJSON, EARTHFORGE_ENABLE_ORC | nlohmann_json 3.10+ CMake package | 10 |
| navigation | extended plus EARTHFORGE_ENABLE_NAVIGATION | Python 3.12+ interpreter and development files, pybind11 CMake package, importable navigationforge.geospatial and navigationforge.camera | 12 |

Additional presets use the same configure, build and test names. release builds
the core in Release. geojson and orc select single adapters. maplibre, osgearth
and cesium enable each native SDK and its benchmark in Release. all combines
the three SDKs, navigation, both JSON adapters and benchmarks. For MapLibre
supply a trusted EARTHFORGE_MAPLIBRE_CONFIG CMake file defining the SDK target
or use a parent project. Use CMAKE_PREFIX_PATH for installed globe SDKs.

For each installed configuration, set the preset name in the first line.

```bash
preset=core
cmake --preset "$preset" &&
cmake --build --preset "$preset" &&
ctest --preset "$preset" --no-tests=error
```

To include the thirteenth test, point the navigation preset at an existing
read-only OpenRoadCode checkout at 122937cd44fd3a5790bb4cb313849ae3f0bcd5c8.
The motion fixture compares both implementations at identical frame times,
including the dateline, heading wrap, snap, prediction cutoff and cached fixes.

```bash
cmake --preset navigation -DEARTHFORGE_ORC_SOURCE="$ORC_SOURCE" &&
cmake --build --preset navigation &&
ctest --preset navigation --no-tests=error
```

The navigation fixture uses an embedded interpreter. Make the reviewed
libNavigationForge package available to that interpreter. The navigation
option adds the Python bridge without changing the core's dependency graph.
Native graphics and hardware benchmarks are separate manual workloads.
See [native setup](native-backends.md).

## Forge CI

Use Forge CI with native C++ support, CMake 3.24+, GCC, Clang, Make, clang-format,
clang-tidy, CTest and Doxygen. The configuration uses separate Debug builds
under build/forge-ci. Formatting covers tracked C++ sources in include, src,
apps and tests. Analysis uses the compilation database for this build.
The pull-request and manual Forge workflow also exercises navigation with the
pinned ORC reference. It uses read-only repository permissions. Optional
graphics builds and hardware validation remain separate.

```bash
source .venv-quality/bin/activate
forge-ci doctor
forge-ci test
forge-ci docs
forge-ci validate
```

The native validation command covers formatting, compilation, analysis, tests
and strict documentation checks. For maintainer-approved formatting changes
use forge-ci format and review the diff. Nomenclature auditing belongs to
Forge CI. Doxygen HTML is generated under build/doxygen/html. Record the
commit, tool versions, actual output and exit status for each run. The test
counts above describe registrations only.
