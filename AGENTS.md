# AGENTS.md — libEarthForge

Adapted from mature OpenRoadCode, libSDRForge, libMusicForge and libNetworkForge repository rules. Applies to all contributors and coding agents.

## Mission and architectural law

**Inspect, reuse, extend; commonize before specializing.**

- Keep libEarthForge a standalone, library-first native geospatial rendering system.
- Audit source, tests, architecture, licenses and existing Forge abstractions before creating new components.
- Define typed, capability-specific, backend-independent contracts first; do not expose vendor types through common APIs.
- Separate domain geometry and scene layers from rendering backends, transport, UI and application composition.
- Keep libMathForge authoritative for reusable geodesic, geometry and flight mathematics; retain navigation domain policy in libNavigationForge and camera policy in EarthForge.
- Keep ORC UI, navigation authority, telemetry collection, process lifecycle and composition in ORC.
- Backends retain their native GPU/graphics resource ownership when required. Do not pretend all engines share one low-level graphics pipeline.
- Preserve working behaviors and regression tests; remove old implementations only after maintainer-approved integration verification.

## Mandatory units policy

**All internal physical quantities shall be SI.** This is a core API invariant, not a recommendation.

- Distances, positions/elevation and altitude: metres (`_m`); speed: metres per second (`_m_s`); acceleration: `_m_s2`; times and durations: seconds (`_s`); temperature: kelvin (`_k`); pressure: pascals (`_pa`).
- Geodetic longitude, latitude, heading, pitch, roll and field of view: **radians** (`_rad`); angular rates: radians per second (`_rad_s`). Radian values are dimensionless SI derived quantities and remain explicitly named.
- Every spatial contract must define its coordinate reference frame, axis conventions and, when relevant, altitude datum.
- **External/legacy ingress adapters must normalize incoming non-SI representations into SI immediately.** Examples include GeoJSON degrees, MapLibre degrees/zoom concepts, external API units and legacy ORC degree-based commands.
- **Only UI presentation may convert internal SI values into display units** (e.g. miles, feet, degrees Fahrenheit). Backend/vendor adapters may translate SI into vendor-required representation as a technical serialization boundary; they must never redefine the domain contract.
- Unit conversions are never allowed to silently change authoritative domain state. No ambiguous plain `speed`, `altitude`, `latitude`, `heading` fields in new public physical contracts; include units in identifiers.
- Pixels, zoom levels, tile IDs, feature counts and other nonphysical representation values are not unit conversions, but must be explicitly distinguished from physical quantities.
- Unit tests must cover conversion boundaries and invalid/nonfinite values. See `docs/units.md`.

## C++ nomenclature and documentation

- Interface names: `RendererIf`, `BoundaryProviderIf`; files: `renderer_if.hpp` and `renderer_if.cpp` (snake_case, `_if` suffix).
- Concrete names: `MapLibreRenderer`, `OsgEarthRenderer`; descriptive filenames without `_if`.
- Use namespace `earthforge`, C++20, RAII, explicit ownership and clear threading, cancellation and shutdown contracts.
- Document public interfaces and callable members with Doxygen `@brief`, `@param` and `@return` where applicable, including units, lifetime, errors and coordinate frames.
- **Forge CI owns naming audits and fixes.** Do not create a parallel local naming enforcement tool.

## Backend and shared features

- Shared geometry and layer behavior must not import vendor backend headers.
- Share boundary geometry, routes, visual vehicle/aircraft state, styling semantics, datasets and diagnostics where feasible.
- Each backend declares capabilities, unsupported operations and hardware prerequisites explicitly.
- Support offline datasets and optional engine selection. No mandatory Chromium, online services or hardware.
- Prioritize Linux x86-64 and ARM64, Raspberry Pi 5, then Pi 4 compatibility; software rendering is needed for Ubuntu VM development.
- Viewer layout target: 1280×720 first, with adaptable secondary displays.

## Working branches, Linear, and safety

- Never create or switch to a new feature branch without explicit maintainer approval. Work on the established authorized branch; never silently modify the default branch.
- Search Linear before creating an issue. Normally maintain one issue per task-specific branch with repository, branch, objective, acceptance criteria, meaningful progress and actual validation evidence. Do not invent issue IDs or mark Done without maintainer acceptance.
- Before switching/pulling, check `git rev-parse -q --verify MERGE_HEAD`. If an unfinished merge exists, investigate it rather than switching, resetting, stashing or discarding work.
- Do not install dependencies or make major architecture, public API, build/install, or quality policy changes without explicit discussion and agreement.
- Preserve unrelated changes; commit focused batches to the authorized branch. Never merge to default without explicit authorization.

## Build, documentation, quality

- Container-first provisioning is mandatory. Always audit existing ORC and Forge infrastructure before adding tooling. Use scripts/setup_native.sh and the shared image for SDKs. Never install system packages without explicit maintainer approval. scripts/setup_host.sh is plan-only unless --install is supplied. Do not provision a host venv as a side effect of SDK selection.
- Keep dependencies.env authoritative for source revisions, OCI base digest, archive snapshot and toolchain. Update recipes, ABI checks, notices, regression cases and docs together. Reuse verified artifacts across repositories. Reject missing pins, mismatched targets, ABI changes and checksum failures. Never fall back to an arbitrary host SDK or compile another MapLibre copy for a consumer.
- Use the existing ORC tools/map_builder outputs read-only. Keep runtime packages independent of development checkouts and container engines. Restrict cleanup to one explicitly selected SDK after confirmation. Preserve documentation, sanitizer, nomenclature and quality gates.
- Use C++20 and CMake. Keep backend dependencies optional and preserve third-party and data attribution.
- Routine local validation uses one incremental navigation preset (native MathForge) (extended or core only when explicitly selected). Do not repeat the full preset matrix locally. Use ccache when available, preserve explicit compiler launchers, and reserve fresh configuration for recovery or certification. Never implicitly select an unrelated active Python environment. Hosted certification retains separate dependency, release and sanitizer configurations; run ORC parity only once in its dedicated job.
- Add deterministic, offline core tests and common backend-conformance tests with explicit capability expectations.
- Keep physical hardware tests separate from portable tests; prefer GitHub Actions Ubuntu runners for automated quality validation.
- Benchmark identical datasets, quality, trajectories and resolutions. Report GPU/driver, frame-time percentiles, first frame, CPU, memory and stability; do not invent results.
- Update README, architecture, install docs and tests alongside the code. Never represent planned files or features as already implemented.
- For future Python bindings, use `ruff check`, `ruff format`, `python -m pytest`; never `python -m ruff`. Preserve strict typing and package standards.

## Agent execution / cost policy

Agents do architecture, implementation, meaningful test development, static source review, documentation and approved commits. The maintainer runs Forge CI, full quality gates, remote monitoring, platform/hardware validation and final acceptance.

Do not execute tests, builds, lint, formatting checks, benchmarks, validation scripts or CI workflows without explicit maintainer authorization. Never report an unrun test as passing.

## Diagnostics / Termux

- Before providing test commands include `git fetch origin`, `git switch <existing-branch>` and `git pull --ff-only`, subject to merge safety.
- Show actual stdout and stderr, keep temporary diagnostics in `$TMPDIR` (Termux `$PREFIX/tmp` fallback), not `$HOME` or a hardcoded `/tmp`.
- Prefer `forge-clipboard` or fallback `termux-clipboard-set`; copy output not command text, preserve the original exit status, and never use a live clipboard pipeline for USB-sensitive operations.
- Do not expose credentials, identifying machine paths, or precise location in diagnostics.

Native SDK production must retain incremental workspaces isolated by recipe and
builder image. Keep mutable build state separate from verified SDK payloads;
failed packaging or probes must not publish incomplete artifacts.
