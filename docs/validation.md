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
| core | None | None | 7 |
| extended | EARTHFORGE_ENABLE_GEOJSON, EARTHFORGE_ENABLE_ORC | nlohmann_json 3.10+ CMake package | 9 |
| navigation | extended plus EARTHFORGE_ENABLE_NAVIGATION | Python 3.12+ interpreter and development files, pybind11 CMake package, importable navigationforge.geospatial | 10 |

For each installed configuration, set the preset name in the first line.

```bash
preset=core
cmake --preset "$preset" &&
cmake --build --preset "$preset" &&
ctest --preset "$preset" --no-tests=error
```

The navigation fixture uses an embedded interpreter. Make the reviewed
libNavigationForge package available to that interpreter. The navigation
option adds the Python bridge without changing the core's dependency graph.
Native graphics and hardware benchmarks are separate manual workloads.
See [native setup](native-backends.md).

## Forge CI

Use Forge CI with native C++ support, CMake 3.24+, GCC, Make, clang-format,
clang-tidy, CTest and Doxygen. The configuration uses a dedicated Debug build
under build/forge-ci. Formatting covers tracked C++ sources in include, src,
apps and tests. Analysis uses the compilation database for this build.
The optional adapter presets above require separate runs.

```bash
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
