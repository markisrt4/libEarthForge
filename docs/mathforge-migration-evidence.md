# Native mathematics migration evidence

## Scope

Maintainer-reported Termux ARM64 Release measurements, preserved before removal of
the embedded NavigationForge Python adapter. These are historical measurements,
not new runs or raw machine-generated transcripts. Times are nanoseconds per
operation; speedups compare median times. They are not renderer FPS measurements.

## Motion benchmark

Source: commit 2cd70fce993dd4460608476356bbc79a325f64e2,
`tests/benchmarks/mathforge_motion_benchmark.cpp`.

256 varying inputs, 100,000 iterations per sample, five rotating repetitions,
1,000 warmup iterations per adapter/operation. 4.5 million timed operations.

| Operation | Adapter | Median ns | Min ns | Max ns | Speedup vs Python |
|---|---|---:|---:|---:|---:|
| Distance | Legacy C++ | 23.710 | 22.978 | 24.302 | 115.698 |
| Distance | MathForge | 27.829 | 26.883 | 29.082 | 98.576 |
| Distance | Embedded Python | 2743.247 | 2621.733 | 2756.416 | 1 |
| Destination | Legacy C++ | 60.895 | 59.516 | 63.147 | 49.247 |
| Destination | MathForge | 67.679 | 66.265 | 78.108 | 44.311 |
| Destination | Embedded Python | 2998.876 | 2940.940 | 3105.416 | 1 |
| Combined | Legacy C++ | 91.419 | 90.758 | 95.949 | 63.407 |
| Combined | MathForge | 97.024 | 95.757 | 102.463 | 59.743 |
| Combined | Embedded Python | 5796.557 | 5736.698 | 5911.601 | 1 |

Interpreter startup: 23.8801 ms. Benchmark reported PASS.

## Flight benchmark

Source: commits 87fdc74ed3415de374184239987b340f22b28253 and
3f5eb0783c72ae10cc8c11871694b6546e5299ea,
`tests/benchmarks/mathforge_flight_benchmark.cpp`.

256 varying aircraft configurations, 100,000 iterations per sample, five rotating
repetitions, 1,000 warmup iterations. 3 million timed projections.

| Mode | Adapter | Median ns | Min ns | Max ns | Speedup vs Python |
|---|---|---:|---:|---:|---:|
| Cockpit | MathForge | 86.211 | 82.819 | 99.660 | 115.710 |
| Cockpit | Embedded Python | 9975.555 | 9504.079 | 10251.042 | 1 |
| Chase | MathForge | 166.317 | 163.878 | 167.257 | 55.058 |
| Chase | Embedded Python | 9157.113 | 9039.939 | 9189.305 | 1 |
| Orbit | MathForge | 205.428 | 197.853 | 210.587 | 48.514 |
| Orbit | Embedded Python | 9966.230 | 9754.736 | 10232.158 | 1 |

Interpreter startup: 26.1211 ms. Benchmark reported PASS. Six component
checksums were compared per repetition; aggregate checksums are not pointwise
numerical parity evidence.

## Numerical and integration qualification

- Motion edge tests: commit 66ca57d54e5bb4062a33ec454ea97b6cfdf7103d;
  four CTest cases passed. Seam conventions and extreme-distance rounding
  are not guaranteed bitwise identical.
- Flight parity: commit d0d42cb6d12a35642fec388f6a22216fc373de61;
  320 native/Python comparisons, 40 periodicity checks, seven invalid cases.
  Latitude and wrapped longitude tolerance 1e-9 rad, altitude 1e-6 m,
  rotated basis tolerance 1e-8. CTest passed.
- Installed motion: a44ea4a959b16c72819ee36045ca090873a959ff; independent
  CMake application passed.
- Relative scenario: 1e2c932e8056f5606f2bb20d5dbe009dfb6766c7; eight native
  scenario cases and nine launcher cases passed; maintainer reported all five
  interactive tracking modes working.
- Installed flight: 7687dfb9394c87c58d7526f942bca9abac82ee08; independent
  application passed cockpit, chase and orbit checks. Direct ELF dependencies:
  libc.so, libc++_shared.so, libdl.so, libm.so.

MathForge SDK version 0.1.0, pinned revision
ef627d12073eb44aed54bbb2f391b7a2c6be08a7.

## Limitations and reproduction

Historical commits retain the benchmark and parity sources and build options.
CPU affinity, thermal state and frequency were not controlled in the reported
measurements. Raw per-repetition timings and complete original logs are not
included here. Exact-pole flight parity and complete transitive viewer
dependency inspection remain outstanding. Subsequent portable Linux
qualification is recorded below. The comparison measures
native C++ against embedded Python calls, not standalone Python bindings.

## Cross-platform integration qualification (MF-11e.6)

Maintainer-reported results for EarthForge revision
`8f163c752fb6a8f676436d10eddd376661286565` and the pinned MathForge
0.1.0 revision above. These summarize observed logs, not new test executions.

| Suite | Termux ARM64 | Linux x86-64 |
|---|---:|---:|
| Native MathForge preset | 44 passed | 44 passed |
| Native SDK lifecycle | 21 passed, 2 skipped | 23 passed |
| MathForge container lifecycle | 5 passed | 5 passed |
| Independent installed motion and flight | 2 passed | 2 passed |
| ORC motion parity | 1 passed | 1 passed |
| Total | 73 passed, 2 skipped | 75 passed |

The table counts 148 successful executions across these specific suites,
not unique test cases. Historical benchmark, viewer and launcher runs are
excluded. Termux used Clang 21.1.8; Linux used GCC 13.3.0 in the pinned
Ubuntu container. The portable Linux Debug suite completed in 0.65 s
(excluding compilation); the Termux suite completed in 1.51 s.
Linux compilation and tests ran with networking disabled.

### SDK provisioning and identity

Linux extended-amd64 builder image:
`sha256:c6cc05e8aae319c8c3fd8051b01ff388397b71d18174539ab693bf49822a3127`.
Ubuntu snapshot: 20250510T000000Z. The fresh isolated SDK store was
initially absent; provisioning acquired the exact pinned local Git source,
compiled all five static libraries in Release mode, installed headers and
CMake exports, and published the SDK manifest. Store size was 896 KiB.
A subsequent invocation with a nonexistent source path reported
`PASS cached MathForge SDK`. Both fresh and existing stores used identity
`1716e8fc95502d96961e525b28c648039a0c3a5b79724e756272a031d6fc2fb6`.
Identity equality is not proof of byte-for-byte reproducibility.
The temporary store was configured for cleanup; the existing SDK was retained.

### Installed consumers and ORC parity

Independent installed motion and flight applications passed on both
platforms. Linux direct ELF dependencies for both were libstdc++.so.6,
libm.so.6, libgcc_s.so.1 and libc.so.6; neither listed libpython or
NavigationForge. An initial Linux execution attempt failed with permission
denied under the container /tmp mount; moving the temporary consumer builds
to the executable build mount resolved it without source changes.

ORC reference revision: `122937cd44fd3a5790bb4cb313849ae3f0bcd5c8`.
The reference source was exported from Git objects on Termux and transferred
to Linux without modifying either ORC working tree. The
`OrcMotionParity.MatchesReferenceTrajectory` test passed on both platforms
(Linux CTest total 0.08 s; Termux 0.04 s). This establishes parity within
the existing trajectory test and tolerances, not universal numerical equality.

### Remaining qualification

Linux viewer archive generation, provenance receipt validation and runtime
dependency closure remain pending on a graphics-capable development host.
The Termux viewer built and passed 12 native tests; interactive tracking
was confirmed in earlier runs. Portable qualification does not establish
Linux graphics behavior, Release performance, or full hosted CI success.
No hosted workflows were dispatched for these reported runs.

## MathForge v0.2.0 dependency upgrade (EF-M02/M03)

MathForge release revision:
`5e2a7b0794580fcdbd062ec62a04b2efce29b746`.

EarthForge baseline revision: `187a793`, with the dependency
version, revision and CMake package requirements updated to 0.2.0.
No mathematical implementation changes were included.

### Termux ARM64 qualification (2026-12-29)

| Check | Result |
|---|---|
| Compiler | Clang 21.1.8 |
| SDK provisioning | PASS |
| SDK integrity verification | PASS |
| Native MathForge preset | 46 passed |
| Container lifecycle | 6 passed |
| Installed MathForge consumers | PASS |
| Cached SDK reuse | PASS |
| Native CTest elapsed time | 10.72 s |

Total: 52 successful test executions. Installed consumer
validation is included in the native CTest count.

SDK identity:
`fc416e8b1824fbcc2fbf1934dabbf3e28d968d65dcebc27b913ad9b944a61368`.

SDK manifest SHA256:
`adef6bcdf383ba3d7dadd85820e2a7d0002e9538aa0dd40e278d4e360a353cd1`.

Only the incremental mathforge preset was qualified.
Existing core and extended build directories retained their
previous SDK provenance. Linux qualification and hosted CI
certification remain pending.

## EF-M04: Angular mathematics migration

Qualified on Android/Termux AArch64, 2026-12-29.

- MathForge SDK: v0.2.0.
- MathForge source revision: 5e2a7b0794580fcdbd062ec62a04b2efce29b746.
- SDK manifest SHA256: adef6bcdf383ba3d7dadd85820e2a7d0002e9538aa0dd40e278d4e360a353cd1.
- Migration revision: 8e7b218.
- Incremental mathforge preset build: PASS.
- Native CTest suite: 47/47 PASS.
- SDK container lifecycle: 6/6 PASS.
- Installed MathForge consumer regression: PASS.
- Native flight mathematics regression: PASS.
- ORC presentation regression: PASS.
- Entity angular interpolation parity: PASS.

Migration commits:

- 8febf0d: entity angular interpolation.
- d3c29fe: vehicle and camera angle normalization.
- a8b44ad: geographic angle normalization.
- 8e7b218: backend, viewer and scenario normalization.

Intentional retained standard-library operations:

- Public camera and input gesture headers retain standalone implementations.
- Vehicle heading normalization retains legacy rounding behavior.
- Vehicle distance reduction retains circumference-based modulo.
- Flight camera and viewer playback retain temporal modulo.

MathForge dependencies remain private to compiled implementation targets.
No public EarthForge header dependency was introduced.

Outstanding qualification:

- Graphics-enabled Globe, MapLibre and viewer builds.
- Dedicated ORC motion parity fixture was not configured.
- Additional extreme timestamp and nonfinite-input compatibility review.
- Linux and hosted qualification remain pending.
