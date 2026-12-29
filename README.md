# libEarthForge

Native, offline-first geospatial rendering for embedded Linux and desktop systems.

## Status

[Offline CesiumJS](docs/browser.md) covers the independent browser runtime, local asset server and standalone example.

[Geographic assets](docs/geographic-assets.md) covers standalone generation, the dataset manifest and read-only ORC adoption. See the [builder guide](tools/asset_builder/README.md) and [migration inventory](docs/geographic-migration.md).

[Shared geographic features](docs/shared-geography.md) cover retained roads, political boundaries, building geometry, spatial queries and optional offline MVT streaming.
Enable `EARTHFORGE_ENABLE_VECTOR_PACK` for the native SQLite and zlib provider.
The [qualification guide](docs/shared-geography.md#maintainer-validation) covers the read-only
`earthforge-vector-probe`, incremental viewer builds and optional GDAL comparisons.
See the [osgEarth MVT probe](docs/native-backends.md#offline-osgearth-vector-probe) for native SDK and archive checks.
See [installed assets and launchers](docs/viewer.md#installed-assets-and-launchers) for Linux and Termux discovery and viewport settings.

The osgEarth asset viewer supports opt-in [regional roads](docs/native-backends.md#regional-roads-in-the-asset-viewer) with `--native-roads`. GPU batching defaults on and [stroke widths](docs/native-road-performance.md#viewer-pixel-widths) follow viewer zoom.

See [generic entities, themes and maintainer validation](docs/entities-and-styling.md) for the new SDK APIs, backend support and migration requirements.

The C++20 static core provides scene management, orbit, tilt, screen-relative ground pan, vehicle and aircraft tracking, heading-aware marker geometry, WGS84 polylines, boundary topology, validated layers and common styling. `RendererIf` and `CameraIf` define frame submission and map camera control. An optional offline GeoJSON adapter reads the OpenRoadCode boundary schema. Optional native boundary prototypes await maintainer validation. Optional native Python bindings use `EARTHFORGE_BUILD_PYTHON`.

## SDK provisioning

See [native Linux and Termux setup](docs/native-qualification.md) for local
builds, workspace adoption, offline qualification and physical-device commands.

See the [native SDK workflow](docs/native-infrastructure.md) for pinned Linux
builders, importing verified SDKs, lifecycle commands and viewer packaging.
System package installation always requires explicit approval.

## Standalone viewer

The [native viewer guide](docs/viewer.md) covers SDK setup, launch commands, keyboard and touch controls, and deterministic replay. The viewer uses SDL2 and the bundled [offline boundary datasets](data/boundaries/README.md). The three backends await maintainer build and display validation.

The osgEarth imagery stream selects [regional overviews](docs/architecture.md#regional-imagery) from visible coverage, resolution and decoded size. Existing ORC imagery packs need no conversion. Viewer diagnostics report source and prepared raster sizes, requested sampling and cancellation separately.

## Build requirements

For routine local checks, use `bash scripts/validate-local.sh` after explicitly
provisioning the matching [MathForge SDK](docs/mathforge-sdk.md). This runs one incremental portable suite;
full configuration certification belongs to hosted CI.

See [maintainer validation](docs/validation.md) for the core, extended and mathforge presets, optional dependencies, Doxygen and Forge CI.

The default `earthforge` target requires CMake 3.20+ and a C++20 compiler. For `earthforge_geojson`, provide the nlohmann_json 3.10+ CMake package (Debian or Ubuntu package `nlohmann-json3-dev`) and configure with `-DEARTHFORGE_ENABLE_GEOJSON=ON`. CMake downloads nothing. Provision the [GoogleTest archive](docs/googletest.md) before configuring tests. With `BUILD_TESTING=ON`, this adds `geojson_boundary` alongside `boundary_geometry` and `renderer_contract`. See [boundary migration](docs/component-migration.md) for the input contract.

## Purpose

libEarthForge provides a reusable, renderer-independent geographic scene and optional native adapters for:

- **MapLibre Native:** extract OpenRoadCode's existing working 2D/2.5D native map.
- **osgEarth:** evaluate a native terrain/globe renderer.
- **Cesium Native:** evaluate a native 3D Tiles/terrain streaming foundation with a separate graphics renderer.

Cesium Native is **not** a drop-in OpenGL renderer. Each candidate will be assessed for build feasibility, platform support, license obligations, and measured performance before adoption.

The common core owns dataset metadata, independent geographic queries, application overlays, camera interfaces and diagnostics. Native backends own base-map rendering, tile scheduling, native caches, geometry processing, styling and GPU resources. MapLibre's native tile and theme pipeline is the production baseline. Shared geographic snapshots are opt-in experiments or application-supplied overlays, not a replacement for native base maps. See [ownership and migration policy](docs/shared-geography.md#ownership-and-migration-policy).

## SI units, without exceptions in the domain API

**All physical quantities in common APIs, stored scene state, calculations, and renderer contracts use SI units.** Distances and altitude in metres (m), elapsed time in seconds (s), speed in m/s, acceleration in m/s², angles including longitude/latitude in radians (rad), angular rates in rad/s, temperature in kelvin (K), and pressure in pascals (Pa). State coordinate reference systems and altitude datums explicitly.

Any non-SI data arriving from external GIS formats, third-party APIs, or legacy ORC protocols is **normalized once at the ingress adapter**; non-SI data never enters the core. **Outbound conversion into user-selected units is performed only by the UI presentation layer.** Pixel coordinates, source tile indices, strings, counts, and other nonphysical representation quantities are not physical unit conversions. Avoid ambiguous field names: use `altitude_m`, `speed_m_s`, `latitude_rad`, `duration_s`, etc.

## Forge ownership boundaries

- **libMathForge:** reusable native geometry, geodesy and flight mathematics.
- **libNavigationForge:** navigation domain policy and routing.
- **libEarthForge:** geographic scene, visual motion/cameras, layers, dataset presentation and rendering adapters.
- **OpenRoadCode:** UI, authoritative navigation/vehicle state, composition, runtime lifecycle and application behavior.
- **libSDRForge / libWeatherForge:** acquisition and domain data, not drawing.

The initial migration must preserve ORC's existing MapLibre executable/protocol behavior and recorded tests; legacy ZeroMQ is an optional adapter, not a core dependency.

## Structure

```text
include/earthforge/    Public contracts (interfaces, geometry, scene, layers, ...)
src/                   Core and optional backend implementations
src/backends/          maplibre/, osgearth/, cesium_native/
apps/                  Standalone viewer and benchmark
src/bindings/python/   Optional native bindings
tests/                 Unit, integration, backend conformance, hardware
benchmarks/            Reproducible comparison scenarios
scripts/               Host, environment and native SDK installers
development/           Developer-only tooling
docs/                  Architecture, SI policy, ORC extraction audit
```

See [architecture](docs/architecture.md), [SI policy](docs/units.md), [ORC source audit](docs/orc-rendering-audit.md), and [agent instructions](AGENTS.md).

## Development roadmap

1. Preserve and document the existing ORC rendering contracts and data formats.
2. Define a minimal capability-oriented common core and a boundary/polyline vertical slice.
3. Extract MapLibre Native as an optional adapter without changing existing ORC behavior.
4. Prototype osgEarth and Cesium Native separately.
5. Run equivalent workloads on Ubuntu software rendering and Raspberry Pi 5 hardware.
6. Integrate common routes, vehicles, aircraft, terrain, imagery and buildings incrementally.

The library has an MIT license; upstream libraries and redistributed map data retain their own licenses and attribution requirements.

## Vehicle presentation

`VehicleMotion` and `VehicleFollow` are part of the core and require the
pinned MathForge v0.2.0 SDK in every preset. The required static components
are Core, Geometry, Geodesy and Statistics.
No embedded interpreter is required. See [SDK provisioning](docs/mathforge-sdk.md).

The core also provides `Overlays` for aircraft, routes and POI hit state and
`Catalog` for offline dataset selection. Neither requires additional packages.

See [native backend setup and limitations](docs/native-backends.md) for the
optional offline boundary and overlay prototypes and host graphics requirements.

The deprecated optional `EARTHFORGE_ENABLE_ORC` JSON adapter accepts camera, vehicle and GeoJSON overlay
commands without a broker. `EARTHFORGE_BUILD_BENCHMARKS` adds a Linux
measurement executable per enabled backend. See the [measurement protocol](docs/native-backends.md#linux-measurement-protocol).

## Host dependencies

Run `scripts/setup-host.sh` on Ubuntu before building. See [host setup](docs/host-setup.md) for optional profiles and SDK requirements.

## Optional flight and scene services

The core provides native
chase, cockpit and orbit poses for the globe viewers. The common scene supports
ordered, independently visible layers, incremental track updates, projection-based
picking, attributed tile contracts and renderer statistics. See the
[architecture](docs/architecture.md#flight-and-scene-extensions) and
[host setup](docs/host-setup.md) for dependencies and unsupported operations.

## Standalone tools

Use `scripts/earthforge-assets --help` for planning, generation, validation,
installation and scene export. Use `scripts/earthforge-sdk --help` for SDK
selection and `scripts/earthforge-ui` for the managed viewer. The Termux
launcher `scripts/run-termux.sh` accepts optional EARTHFORGE_MAP_PACK and
EARTHFORGE_SCENARIO paths. EARTHFORGE_BUILD_JOBS supersedes BUILD_JOBS.
Previous script paths remain available, including those pinned by SDK recipes.

Public binaries use earthforge- and kebab-case. Shell entry points start with
a verb. Workflows and configuration use kebab-case, Python modules and C++
files and targets use snake_case, and environment overrides use EARTHFORGE_.
The `earthforge_viewer` target produces `earthforge-viewer`. The `vector_probe`,
`osgearth_vector_probe` and `benchmark_<backend>` targets produce
`earthforge-vector-probe`, `earthforge-osgearth-vector-probe` and
`earthforge-benchmark-<backend>`. Each retains a copy under its target name. Forge CI owns source naming.
The native-only viewer archive uses `scripts/package-viewer.sh` through the
offline native job. The standalone `earthforge-assets` wheel comes from
`pyproject.toml`. Neither the builder nor optional Python bindings are viewer
runtime dependencies. See the [quality policy and integration gates](docs/validation.md#forge-ci).

The asset suite checks published paths and formats against
`tools/asset_builder/tests/public-contracts.json` with the current toolchain.
