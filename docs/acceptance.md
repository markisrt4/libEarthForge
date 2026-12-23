# Acceptance profiles

Run from the repository root with Python 3.11 or later. The runner does not
provision SDKs, build native targets or download geographic data.

```sh
python scripts/acceptance.py discover --build build/viewer-termux
python scripts/acceptance.py offline --build build/viewer-termux --require-all
python scripts/acceptance.py rendering --build build/viewer-termux \
  --backend maplibre --seconds 15 --longitude 0 --latitude 0 --zoom 2
python scripts/acceptance.py browser
python scripts/acceptance.py browser --cesium "$CESIUM_BUILD" --require-all
```

Native rendering accepts explicit dimensions, camera coordinates, scenario,
map pack, shared geography and osgEarth asset root. Optional thresholds
`--min-fps`, `--max-p99-ms`, and `--max-rss-mib` fail on missing or
out-of-range measurements. Inventory checks are lightweight by default;
`--full-asset-check` requests the catalog's comprehensive checks.
`--detailed-inventory` includes individual discovered paths. Hidden paths
are counted, not excluded; inventory does not establish renderer residency.

Browser acceptance runs server regressions independently of native CMake.
With a local SDK, it additionally starts the real loopback HTTP server,
probes application and SDK transport, scene and boundary responses, and
checks rejection of an unregistered path. Repeat `--pack` to mount
compatible immutable packs. HTTP acceptance does not execute JavaScript
or verify WebGL. Without a supplied SDK, the HTTP probe is skipped.

JSON is written to stdout; diagnostics go to stderr. Exit status is nonzero
on failed steps, or skipped steps with `--require-all`. Individual optional
pytest skips do not count as skipped steps. The revision identifies the
source checkout, not the provenance of existing compiled binaries.
Viewer frame counts are loop completion evidence, not display scanout.

Network tool discovery reports executable presence only. External network
isolation is not verified or enforced. `--require-network-isolation`
fails closed. Loopback transport is not evidence of external isolation.
Actual WebGL, network enforcement and cross-backend hardware qualification
remain separate outstanding work.

## Experimental network observation

The optional `--audit-network` and `--require-no-external-network` flags use strace to observe a workload process tree. Strict mode rejects inconclusive observations. Neither flag enforces network isolation. Android socket delegation, connected sockets without decoded endpoints, inherited descriptors and incomplete traces limit coverage. On unrooted Termux the browser HTTP workload passes, but strict observation remains inconclusive. Native strict observation is not yet qualified. The audit wrapper has no independent overall timeout; use only bounded, supervised workloads. Do not use traced timings as performance qualification evidence.

Comprehensive network auditing and isolation are deferred to external qualification tooling. EarthForge has no new runtime or build dependency on another Forge library. HTTP acceptance does not establish WebGL execution or network isolation.
