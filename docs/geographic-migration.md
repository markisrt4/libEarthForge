# Geographic migration inventory

The source snapshot is markisrt4/OpenRoadCode master at ca120459. EarthForge started at b0903b7.
Paths below are relative to ORC unless marked as destinations. Builder destinations live in
`tools/asset_builder/builder`. ORC code is MIT licensed. See [the original license](OpenRoadCode-LICENSE).
Provider rights apply separately. Keep all ORC implementations until consumer acceptance.

## Branch reconciliation

Remote heads were rediscovered before work. The comparison used branch-only history from
master, changes from common ancestors and targeted source and regression review. A stale tip's
missing newer code is not a deletion proposal. The rows without a geographic finding reflect
screening of the relevant paths and history, not a line-by-line review of unrelated modules.

| ORC head | Revision | Disposition |
|---|---|---|
| master | ca120459 | Baseline for Python generation and offline readers |
| feature/earthforge-integration | ca120459 | Identical commit to master |
| feature/flight-camera | fc93ea03 | Separate coverage, redraw, warmup, tracking and performance changes below |
| feature/navigationforge-valhalla-build | b63a1954 | Use graph contract from f1b9b503, exclude routing dependencies |
| feature/android-integration | 0cdf9e4f | Mid-zoom paint and opacity changes, saved places, timestamp comparison and camera tests stay with ORC |
| feature/cpp-validation | 4bd36925 | Headless transport and POI/weather tests, renderer diagnostics and pinned renderer gate stay with ORC and Forge CI |
| feature/noaa-rf-weather-provider | 06b4eee6 | Weather provider and overlays stay application-owned |
| feature/responsive-display-layout | 74ad0445 | Navigation rail sizing is presentation |
| orc-ui-polish | 366fb6e2 | Speed limits, radar and home map presentation. Multiple merge bases, no builder replacement identified |
| orc-ui-refresh | eabb6bdb | UI composition |
| bluetooth-integration | 3105856e | No separate geographic generator identified |
| camera-perception | 7a34f15b | Vision camera lifecycle is independent of geographic camera poses |
| camera-perception-refresh | db64dd70 | Vision integration |
| diagnostics-screen | 21f5954c | Diagnostics presentation |
| feature/libavforge-vision | 45dee3c9 | Vision providers |
| feature/mar-34-can-discovery | 07fa80ec | Vehicle discovery |
| feature/repository-onboarding | 4d4c11a8 | Ancestor of master |
| feature/sms-messaging-gateway | 37e398d0 | Messaging |
| vehicle-diagnostics-integration | 578f0522 | Vehicle diagnostics |

The Python comparison also parsed changed modules, comparing function bodies
without whitespace or line-number metadata against the first merge base. This
isolated two builder changes on the routing branch, _build_valhalla and
_prepare_output_dirs, plus rollback coverage. No changed builder function
appeared on flight-camera. Its Python changes include catalog signatures,
camera state and the HTTP handler. Android's map style changes are JSON,
so the code comparison was supplemented with template and history review.
This screen can miss shadowed names and module-level policy changes.

### High-value differences

* In `frontends/web/cesium/local_terrain.js` dbca11ad, a source touches the mesh
  exactly when both axes have at least one eligible sample. EarthForge's
  `GeographicExtent::covers_terrain_sample` tests the 33 coordinates on each axis
  with the same interpolation order. It handles poles and wrapped coverage. Split
  crossing meshes. The native test compares against 1,089-point traversal
  (ORC d7f8ec2f and b3535e86). Callers must still filter minimum zoom. Renderer
  scheduling of this helper is pending.
* In `local_map_tiles.js` dd1f8375, the four nearest adaptive tiles are ranked
  by ground focus before center. Compare wanted IDs as a set, avoid duplicate
  readout changes and render requests, and discard an old completion even if
  an ID was re-requested. Keep pumping the queue on unchanged selections.
  Preserve 0566f9d5 and b3535e86 as browser-side reference tests. Existing
  native FeatureStream suppresses requests at unchanged tile centers, cancels
  superseded work and retries failures. It does not implement the browser's
  building tile queue. Set equality, re-entry and redraw parity remain open.
* In `apps/launchers/cesium_embedded_viewer.py` c975f029 and f0b41ef7,
  retain catalogs across launches and invalidate on resolved manifest changes,
  including atomic replacement. 2d1648f5 checks overlapping discovery and startup.
  EarthForge CLI rereads catalogs. A retained native installation watcher is pending.
  SDK-only HTTP caching in cesium_viewer_server.py, Chromium prewarm, fallback
  and concealment remain ORC concerns.
* In `apps/orcUi`, `apps/map_renderer` and `frontends/web/cesium/viewer.js`,
  fcf0e823 adds tracked aircraft commands. Tests 526915fe, 941f6cb2, c44e6f19
  and afd31b63 cover inactive cameras, adaptive resolution, picking and redraw.
  Keep ADS-B selection and overlay controls in ORC. Preserve the native viewer's
  frame-time and repository counters. Resolution adaptation and performance
  equivalence have not been measured.
* f1b9b503 stages NavigationForge's graph, rewrites mjolnir paths for activation,
  retains a backup and restores on rename failure. The branch still builds
  Valhalla and adds spatialite, unzip and a NavigationForge requirement. None
  are needed by EarthForge. `libNavigationForge` at 9845d8e already provides
  `navigationforge.valhalla_graph.build_graph`. ORC passes the same PBF to
  both pipelines and owns vehicle activation. No NavigationForge edits needed.

## Source and destination ledger

Unless annotated, source revision is ca120459. Earlier commits identify relevant history.
A partial move preserves the source path as a fallback.

| Source group | Destination and disposition |
|---|---|
| tools/map_builder/builder/{geofabrik,selection,tui,cli}.py | Same module names and earthforge-assets. Region selection retained, fixture hierarchy corrected. ORC routing flags excluded |
| build.py, Dockerfile, toolchain.lock, scripts/build-image.sh, templates/process-census-primary-roads.lua (4b29d9e2) | build.py, generate.py, asset-only image and Lua. PBF verification, history merge, Tilemaker and separate Census provider. Full combined vehicle release remains ORC |
| validate.py, inspect_mvt.py, poi_index.py, web_urls.py | Corresponding Python modules. MVT wire diagnostics, search, GeoJSON. Native decoding stays in earthforge_vector |
| style.py, openroadcode-style.json, fidelity_test.py, scripts/deploy-to-srv.sh | Vehicle styling, glyph deployment and application smoke checks stay in ORC. Boundary inputs from b93839bb and 6365ed14 can be registered in place |
| map_3d.py, building_geometry.py, building_parts.py (e1cdfad6, 57b8607b), development/maps/build_regional_buildings.py | Configurable footprint extraction, relation holes, part ownership, adaptive subdivision and validation. Native load_building_tile produces FeatureLease snapshots. Regional dispatch and site audit remain ORC. Standard 3D Tiles export pending |
| install_3d.py, map_3d_menu.py, map_pack_builds.py, map_pack_menu.py, map_pack_selection.py | Partial. inventory, import, install and TUI replace generic entry points. Checklist, selective staging, remote jobs and vehicle activation still use originals |
| terrain.py, development/maps/download_detroit_terrain.py, regional_terrain.py, terrain_regions.py, build_metro_terrain_tile.py, build_terrain_row.py, assemble_regional_terrain.py (14bed184, b3647abc) | terrain.py and raster.py. Configured grids, tile-local recovery, parent/child checksums and schema-3 assembly. No regional defaults. EPQS fallback remains callable separately |
| development/maps/{static_tile_trial,static_region_sources,static_region_build,build_terrain_detail,build_us_terrain}.py (73a50679, d2b42042) | source.py, static_region_sources.py and raster.py. Staged crops, endpoint alignment, spacing budget and paged coarse grids. Full state dispatch and remote certification pending |
| development/maps/{download_us_terrain,install_us_terrain,install_terrain}.py (3d0c3aa6, 166f7e23) | local_us_terrain.py and archive.py read existing pages and checked ZIPs. GitHub job pagination, split-state reuse and fleet activation remain in ORC |
| apps/launchers/{terrain_mesh_sampler,local_terrain_pack,local_us_terrain}.py (102189e4, f288db33) and ui/navigation/local_terrain_state.py | Same names. Radian grids, dyadic mesh lattice, seam blending, bounded caches and legacy paging. No ellipsoid conversion |
| development/maps/{download_detroit_imagery,regional_imagery,imagery_regions,build_imagery_detail}.py (99b3a9db, ebf9670e) | naip.py, regional_imagery.py, static_region_sources.py, raster.py. 4×4 export mosaic, gap alpha, GDAL WebP pyramids. Explicit bounds replace pilot catalogs |
| apps/launchers/{local_imagery_pack,local_imagery_pyramid,local_map_tiles_pack}.py and ui/navigation/local_*_state.py | Immutable types and imagery readers migrated. Building pack validation in map_3d.py. Independent browser mounts in browser/serve.py. ORC retains its launcher |
| building_artifact.py, imagery_artifact.py, terrain_artifact.py, development/maps/{artifact_identity,prebuilt_imagery,install_buildings,install_imagery_detail}.py | catalog.py and archive.py. New fingerprint and descriptor. Legacy ZIP input with checksums. Release lookup, old profile approval and selective installation not replaced |
| development/maps/{detail_coverages,state_map_catalog,statewide_detail_plan,build_statewide_detail,resume_statewide_detail,download_statewide_detail,summarize_statewide_detail}.py (ed3f7099, a91591b1) | Partial. Replace fixed catalogs with specs, retain source partitioning and keyed reuse. Distributed cell retry and summaries still pending |
| development/maps/{download_detroit_map_tiles,download_detroit_buildings,build_reference_globe,audit_building_site,install_cesium}.py | Site diagnostics and web SDK installation remain in ORC. Standalone remote building and composite imagery tile import still pending |
| development/termux/{install_terrain,pull_navigation_data,build_navigation_stack,start_map_renderer}.sh and scripts/runtime/{pull_navigation_data,install_navigation_style,start_map_renderer,start_navigation_service}.sh | Keep device paths, service lifecycle, rsync filters and application overlays in ORC |
| scripts/runtime/{download_navigation_release.py,navigation-data-catalog.json} (90803242) | Preserve ORC split tar stream, checksums, producer termination and routing smoke routes there. EarthForge accepts geographic ZIPs only |
| .github/workflows/{us-coarse-terrain,build-michigan-terrain,build-metro-detroit-imagery,build-state-map-data,michigan-statewide-detail,map-pack-menu}.yml | geographic-assets.yml provides manual single-spec generation, cache recovery and optional local packaging. No release publication or distributed fan-out |
| tools/map_builder/tests, apps/launchers/unit_test, frontends/web/cesium/unit_test | Ported selection, MVT, search, source retry, imagery, building and mesh tests. Added native coverage equivalence and offline integration tests. Browser layer regressions migrated to browser/js/unit_test. Release, full catalog, deployment and hardware tests remain upstream |

See [asset builder usage and adoption](../tools/asset_builder/README.md) for the replacement interfaces.

## MAR-122 · EF-05 and EF-08 ownership

Review of ORC `feature/earthforge-integration` against EarthForge EF-03/04.
The following ORC paths and tests remain upstream for consumer verification.

| ORC reference | EarthForge mechanism and regression | Remaining consumer work |
|---|---|---|
| tools/map_builder/tests/test_build.py and test_style.py | asset_builder generate, catalog and validate own staged packs. map_pack_test and test_generated_style exercise source resolution, reference data, layer order and extrusion expressions | Supply a licensed style and real source-layer mappings. ORC retains regional release selection, vehicle paint and label policy |
| apps/map_renderer/src/map_view.cpp | Geography owns retained geometry, containment and bounded nearby queries. geographic_draws resolves zoom and theme. geography_test covers seam queries and hidden paint | ORC maps search categories and rendered IDs to application actions. Native basemap feature queries remain backend-specific |
| apps/map_renderer/src/vehicle_motion.hpp and component_test/vehicle_motion_cli.cpp | Entities, entity_primitives and Scene::pick share sampled poses, projected heights and visibility. entities_test covers overlapping icons. vehicle_motion_test covers seam prediction and camera follow. vehicle_marker_test retains chevron pixel checks | Use generic tracks and caller icons for new products. Keep legacy follow thresholds and glyphs isolated to compatibility callers |
| apps/map_renderer/src/map_view.cpp gesture and click handlers | CameraIf, CameraControls and Scene own pose, projection callbacks and draw-order picking. scene_test and flight_scene_test cover camera rejection, clipping at the seam and layer priority | ORC owns windows, event dispatch, aircraft versus weather priority, transport, service startup and UI state |

For the generated-pack bridge set `EARTHFORGE_MAP_PACK_TEST` to the built
map_pack_test executable when running test_generated_style. It uses the
shared specification helper and synthetic SQLite tiles in place of the
external PBF compiler. Real tile production, GPU rendering and consumer
cutover still require separate acceptance. No ORC deletion is implied.

## v0.2.0 backend-independent asset migration

Acquire once, generate selectively, render anywhere. EarthForge owns source acquisition,
provenance, coverage, catalogs, build planning, validation, distribution and installation.
Renderers consume supported representations; they do not own separate acquisition pipelines.
Preserve legacy packs and CLI contracts until replacement qualification.

| Work package | Deliverable | Qualification |
|---|---|---|
| EF-A13 | Audit pinned MapLibre Native, osgEarth, Cesium Native and OpenSceneGraph SDKs, enabled drivers and EarthForge adapters; distinguish upstream capability from implemented integration | Pending |
| EF-A14 | Shared source identity and cache; explicit derivative requirements, conversion recipes, versioned catalog and selective installation using existing builder services | A14a–c locally qualified. A14d–e implemented, validation pending |
| EF-A15 | Cross-backend fixtures for coordinate alignment, vertical datum, no-data, terrain seams, imagery orientation, building heights and coverage; native and cloud compatibility | Pending |

EF-A13 runs alongside EF-A00 and gates format selection for EF-A08/A09. EF-A14
extends EF-A01/A02/A03/A04/A10 rather than duplicating their services. EF-A15
feeds EF-A05/A11 and gates removal under EF-A12.

Candidate formats (not yet qualified): COG/GeoTIFF elevation and imagery,
OSM PBF source and MVT distribution, GeoPackage/GeoParquet footprints,
glTF/GLB models, 3D Tiles, quantized mesh and encoded RGB elevation.
Use standard formats and upstream tools where supported. Do not require
every backend to consume every format or generate every derivative.
Preserve existing EarthForge packs as supported representations.

A derivative identity must account for source checksums, coverage, resolution,
CRS, vertical datum, no-data policy, conversion parameters and tool versions.
Share identical compatible derivatives across backends. Keep acquisition and
conversion separate so a new backend does not trigger unnecessary downloads.
Unknown or incompatible vertical datums must not be silently combined.

Extend the existing earthforge-assets CLI and TUI through shared planning
services to report required, reusable, missing and unsupported representations,
estimated storage and execution options when known. Local and cloud execution
must consume the same build specification. Backend-specific output is opt-in
or selected by an explicit capability profile. No paid infrastructure without approval.

This is an accepted architectural direction, not a completed capability audit.
No new format support or execution qualification is implied by this ledger.

### EF-A13 initial pinned-backend source audit

Reviewed migration branch at d6f1655. Pins are from dependencies.env, not
inferred from installed SDKs. Integration findings are source evidence only;
driver availability, upstream format support and runtime qualification remain open.

| Backend | Pinned revision | Implemented geographic path | Outstanding |
|---|---|---|---|
| MapLibre Native | 10453c1ec49199931c3860dd35e8da858ba2a7b4 | Offline style JSON, shared geographic features and HTTP XYZ raster overlays in src/backends/maplibre/maplibre.cpp | Confirm pinned raster-dem support, offline imagery and vector transport, projection and terrain behavior |
| osgEarth | 161f3b30e690822daa54d381bb4b2d7fd6adbc25 | make_osgearth_assets, custom ElevationLayer over TerrainPackProviderIf, prepared GDALImageLayer imagery/VRT, shared globe geometry | Qualify installed GDAL drivers, direct COG elevation, hierarchical fallback and datum conversion |
| Cesium Native | c7d37dbf6f058e601f2a771df0afaac8e305e858 | CesiumGeospatial WGS84 projection and shared OSG ellipsoid/geometry | No native terrain, imagery or 3D Tiles loading in current adapter; streaming and renderer integration required |
| OpenSceneGraph | 3.6.5 / a827840baf0786d72e11ac16d5338a4ee25779db | Shared globe.cpp scene and building_mesh.hpp geometry infrastructure | Audit installed plugins; do not assume an independent geographic paging engine or require separate derivatives |

Evidence: dependencies.env; scripts/sdk.py; scripts/sdk/osgearth.cmake;
docs/native-backends.md; src/backends/maplibre/maplibre.cpp;
src/backends/osgearth/{osgearth.cpp,terrain_layer.hpp,imagery_layers.hpp};
src/backends/cesium_native/cesium_native.cpp; src/backends/globe.cpp.

Prioritize existing terrain packs and georeferenced source rasters for osgEarth,
and existing vector distribution for MapLibre. Keep quantized mesh, terrain RGB
and 3D Tiles as candidate derivatives, not mandatory outputs. Do not generate
large backend-specific datasets before a consumer and format are qualified.
The initial source audit does not certify any SDK driver or rendering result.

Extend existing map_pack_test, terrain_pack_test, vector_pack_test,
building_pack_test, native_relief_test, terrain_coverage_test and seam_test
for EF-A15 where applicable. Add small deterministic fixtures before large
regional builds. Keep EF-A13 open until pinned upstream format capabilities
and installed SDK driver evidence have been reconciled.

## EF-A16 Application independence and repository standardization

EarthForge is a standalone product. Consumers adapt to its public contracts;
EarthForge must not require OpenRoadCode source, imports, installation paths,
release infrastructure or application-specific defaults. Historical migration
documentation, attribution, license notices and generic legacy format readers
are permitted. Regional fixtures are not core application policy.

- EF-A16a: inventory consumer references, paths, dependencies, format identifiers and public tools.
- EF-A16b: establish canonical naming conventions: kebab-case public executables
  with earthforge- prefix, verb-first kebab-case shell scripts, snake_case Python
  modules and C++ files/targets, EARTHFORGE_ environment variables, kebab-case
  workflows/configuration and versioned format identifiers.
- EF-A16c: consolidate public tooling around discoverable commands; retain
  compatibility wrappers where required. Audit existing entry points first.
- EF-A16d: reconcile repository organization without gratuitous file moves.
- EF-A16e: introduce canonical EarthForge-owned format identifiers for new
  outputs; preserve standard interoperable identifiers and existing manifest hashes.
- EF-A16f: isolate legacy format aliases in generic compatibility readers;
  document deprecation and migration without rewriting installed datasets.
- EF-A16g: add configurable convention checks, aligned with future Forge CI
  0.13 policies without requiring an unreleased Forge CI version.
- EF-A16h: qualify standalone provisioning, generation, validation, installation
  and rendering without consumer repositories present.

Run A16a/b before expanding A14. Audit actual format readers and writers before
renaming identifiers. Preserve existing public CLI contracts until replacements
are qualified. Proposed new public commands are not implemented contracts.

## EF-A17 Geographic entity abstraction

Audit existing VehicleMotion, VehicleFollow, entity and overlay contracts for
application-specific assumptions. Retain geographic vehicle and aircraft
presentation capabilities; prefer composable position, orientation, motion,
tracking and styling contracts over a mandatory entity inheritance hierarchy.
Do not introduce speculative entity types or break existing APIs without a
qualified replacement.

## EF-A18 Application protocol adapter extraction

Coordinate with OpenRoadCode feature/earthforge-integration (audited at
5e32f6a07bca54049daf4f1aa091f0324fadaabc). Its existing EarthForge adapter uses
native motion and follow directly but calls apply_orc_overlay and requires
EarthForge::ORC from v0.1.0. Audit all callers before extracting the legacy
JSON protocol into the application. Retain generic GeoJSON parsing and typed
presentation services in EarthForge. Preserve attribution and regression parity.
Remove the application-specific CMake component only after replacement
integration is qualified against the new package. Keep v0.1.0 intact.

Use adapter, not consumer, in new integration component names. In OpenRoadCode,
rename apps/map_renderer/earthforge_consumer to earthforge_adapter atomically
with its build, CI, runtime discovery and documentation references. Name the
standalone qualification executable orc-earthforge-probe. Audit target-name
collisions with the existing orc_earthforge_adapter library. Do not rename
external package qualification fixtures as adapters unless they actually adapt.
Keep protocol extraction isolated from unrelated geographic pipeline changes.

### EF-A16–A18 qualification ledger

Maintainer evidence on Termux ARM64 with Clang 21.1.8 precedes the package
cleanup. EarthForge f1ec8f8 with ORC disabled passed 41/41 native tests.
OpenRoadCode 0adf85262 built the adapter against current and legacy packages
and passed 2/2 protocol cases per package. Both rendered geography and frames
on hardware Zink/Turnip and software Zink/llvmpipe. The legacy installation
lacks an exact Git revision, so this establishes compatibility only.

The application owns JSON commands and feedback. Its legacy coordinate fallback
remains until older packages retire. EarthForge retains optional protocol
compatibility, explicitly selected reference parity, read-only legacy dataset
readers and attribution. No application checkout is required for normal builds.
The external_consumer fixture checks the installed package and keeps its name.
Public SDK instructions use earthforge-sdk. Underscore aliases and pinned SDK
recipe paths remain for compatibility. FORGE_* builder variables belong to the
existing container contract. No new platform dependency was added.

Pending validation covers isolated ON/OFF installs, provenance and incremental
reinstall, repeat adapter and EGL checks, and Linux window/in-process parity.
Keep the optional compatibility component until those gaps are reviewed.

### EF-A14a–c shared foundation

- **A14a** — The asset builder's capabilities.py ties adapter operations to
  the four A13 pins. Only implemented paths participate in planning.
  OpenSceneGraph provides shared geometry infrastructure. The Cesium adapter
  uses shared globe geometry. Neither implies native geographic streaming.
- **A14b** — derivatives.py matches generation inputs to selected adapters,
  deduplicates compatible representations and checks installed artifacts
  through the catalog. See the [planning API](../tools/asset_builder/README.md#geographic-planning-api).
- **A14c** — identities.py separates source, geographic dataset and derivative
  keys using the catalog serializer. Manifest and archive identities are unchanged.

Maintainer regression for b858819 with the aadb783 import correction recorded
104 passed, 2 skipped and 10 subtests passed in 6.60 seconds. This evidence
predates A14d–e. A13 driver qualification and A15 alignment checks remain open.

### EF-A14d–e CLI and reusable processing

- **A14d** exposes the registry, identities and shared planner through
  earthforge-assets. The root pytest configuration resolves the builder package
  without a manually exported PYTHONPATH.
- **A14e** extends generation with opt-in verified reuse. Geofabrik keeps its
  resumable PBF and index paths with serialized refreshes. The crop, raster
  and terrain processors retain their recovery logic. Cache entries use the
  existing input identities, catalog hashes and manifest validation. Workflow
  restore prefers the exact plan, then the same source. Only the managed cache
  is saved. Published output directories stay outside it.

See [CLI and cache usage](../tools/asset_builder/README.md#planning-and-verified-reuse).
No converter, new manifest schema or remote execution provider is introduced.

### Qualification findings and follow-up

Standalone generation, validation, export and installation passed in maintainer
qualification. Generic scene rendering remains blocked by the imagery-specific
scene exporter and hardcoded viewer boundary discovery. The successful package
and frame probes above do not establish arbitrary layer composition.

- **EF-A16 remaining tooling** — Reconcile
  duplicate packaging scripts, standardize viewer help and review external
  adapter naming. Keep pure package qualification fixtures distinct from adapters.
- **EF-A19 planned** — Backend-independent scene composition with optional
  geographic layers and backend-specific exporters. Allow scenes without imagery.
- **EF-A20 planned** — Catalog-driven native viewer with generic asset-root
  discovery and CLI help. Remove the dependency on fixed boundary locations.

### EF-A14e Termux cache portability correction

Termux Android Python 3.14.10 reported 111 passed, 6 failed, 2 skipped and 10 passing subtests after EF-A14d–e. The first full traceback confirmed that cached derivative assembly depended on unavailable `os.link`. Commits `69efccf` and `c2e99a0` replace internal hard-link materialization with independent copies and add regression coverage for missing hard-link APIs and detached cache entries. This intentionally trades additional storage for portability and isolation during styling and sealing. Existing locking, verification and atomic publication remain unchanged. Local regression and CLI smoke qualification are pending; optimized copy-on-write materialization is deferred.

### EF-A14 Termux qualification

At `30bfa89`, Android Python 3.14.10 passed the focused planning/cache suite (14 passed) and full asset-builder suite (118 passed, 2 skipped, 10 subtests passed, 13.30 s). Skips: Osmium unavailable and optional EARTHFORGE_TEST_IMAGERY fixture unset. CLI smoke qualification passed: MapLibre and osgEarth shared one GeoJSON derivative, transitioning from missing to reusable; source, dataset and derivative cache entries verified; both published outputs validated and their manifests were byte-identical. EF-A14a–e are locally qualified on Termux for the tested scope. Backend driver qualification, large real-world datasets, other platforms and generic scene rendering remain open. Next: EF-A19 scene composition, followed by EF-A20 catalog-driven viewer.

### EF-A19a–b Scene foundation

Commits `8606a08`, `b029f7d`, `c98c8fb` introduce schema-1 scene intent validation and read-only discovery of verified EarthForge manifests, with deterministic identity deduplication and staging exclusion. Layer ordering follows the specification list; imagery is optional. Reference surface, camera, visibility, required flags, opacity and budget are intent only until adapter resolution. Existing osgEarth imagery export is unchanged. Legacy packs without identity manifests remain supported by existing loaders but are not discovered by this new API. Discovery currently verifies complete packs; scalable indexing and coverage selection remain future work. Local regression qualification pending. EF-A19c–e and EF-A20 remain open.

### EF-A19a–b Termux qualification

At `4979ced`, 13 focused tests and 131 full asset-builder tests passed, with two existing skips and ten passing subtests (8.92 s). Scene foundation qualified for tested scope.

### EF-A21 Unified Forge CI quality integration

Target released Forge CI 0.12.4; no intermediate upgrade. A21a: host bootstrap and canonical ci/forge launcher (`08e0e5a`, `90c5433`), pending publication and local qualification. A21b: legitimate Python tooling metadata and dependencies. A21c: mixed-language policy preserving native stages. A21d: TUI qualification and remediation. A21e: hosted workflow consolidation. Existing native container pins and SDK workflows remain unchanged until separately qualified. The current Python policy requires pyproject.toml; packaging responsibilities must be resolved explicitly. New scripts created through the contents API require executable-mode verification. Do not run the bootstrap before release publication.

EF-A21b: root pyproject.toml defines the actual asset builder wheel and installed earthforge-assets entry point; CMake retains native bindings, browser and SDK scripts remain source tooling. Python quality roots cover all four scopes. EF-A21c: candidate ci/forge-ci-mixed.toml preserves native settings and enables mandatory Python stages. Keep active forge-ci.toml native until 0.12.4 publication and coordinated container migration; candidate is not yet active or qualified. Wheel contents, installed CLI, dependency reconciliation, policy preflight and strict diagnostics remain to be tested. Version 0.1.0 matches current CMake project; release bump belongs to v0.2.0 preparation.
