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
| Chase | Embedded Python | 9157.113 | 9039.811 | 9189.305 | 1 |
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
included here. Linux qualification, exact-pole flight parity and complete
transitive dependency inspection remain outstanding. The comparison measures
native C++ against embedded Python calls, not standalone Python bindings.
