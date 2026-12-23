# Retained geographic features

MAR-122 adds a shared, read-only scene for cartographic geometry. Two views
can hold the same tile leases and use different cameras, themes and native
graphics resources. No renderer has to own the geographic repository.

## Ownership and migration policy

Native MapLibre rendering is the production baseline. The standard viewer
must not start the independent feature repository or remove native road and
building paint layers. The existing `--shared-geography` switch is an
explicit experimental comparison, not a production integration requirement.
Do not tune its road colors to approximate the native theme as a substitute
for delegating native base-map rendering.

| Responsibility | Owner | Disposition |
| --- | --- | --- |
| Base-map tiles, scheduling, cache, tessellation, styling and GPU resources | MapLibre | Delegate |
| Terrain and imagery | osgEarth | Delegate where supported |
| 3D Tiles streaming | Cesium Native | Delegate where supported |
| Independent MVT decoding, spatial queries and dataset metadata | EarthForge | Retain outside normal rendering |
| FeatureRepository and generalized corridors | EarthForge | Isolate to explicit query or experimental consumers |
| Camera contract, application overlays and diagnostics | EarthForge | Retain |
| Routing graph and turn restrictions | Valhalla / NavigationForge | Delegate |
| Vehicle UI and application composition | OpenRoadCode | Retain in application |

Initial evidence: the viewer defaults shared streaming to false; its
`FeatureStream` requests 25 visible tiles and 24 speculative neighbours,
and publishes snapshots on the renderer thread. The shared styling and
native layer replacement described below are separate from MapLibre's
native tile pipeline. Device comparison reported changed freeway colors
and slower interaction with shared streaming, and restored responsiveness
with standard rendering. This establishes a path-level regression, not
a measured root cause for each performance cost.

Before removing code, inventory callers on active EarthForge, OpenRoadCode
and NavigationForge branches, compare pinned upstream capabilities, and
record ownership, dependencies, migration and tests for each candidate.
No implementation is cleared for deletion by this initial review.
Production integration must preserve native styling and interactive
performance, avoid duplicate base-map decoding and caching, and keep
independent queries usable without graphics or mandatory GDAL. Compare
identical packs, themes, trajectories and devices; record frame-time
percentiles and input-to-presentation latency, not only average FPS.

## Source audit: build and runtime boundaries

The following findings are based on inspection of CMakeLists.txt,
src/interfaces/renderer_if.cpp, src/datasets/map_pack.cpp,
src/scene/navigation_math.cpp and src/scene/vehicle_motion.cpp.

| Evidence | Disposition |
| --- | --- |
| Optional earthforge_vector target and optional GDAL reference | Retain |
| Core includes geography repository and Threads dependency | Review target separation; preserve public compatibility |
| Viewer links vector target whenever available | Review explicit experimental build boundary |
| Viewer requires navigation and GeoJSON adapters | Review basic viewer dependency requirements |
| JSON target availability implicitly enables theme serialization | Review explicit feature contract |
| Map pack loader strips native road/building layers in shared mode | Isolate experimental path |
| Standard map pack loader adjusts road opacity and national minimum zoom | Preserve observed baseline; trace original requirements |
| RendererIf::set_geography scans features and sorts zoom thresholds on renderer thread | Isolate from native base-map path; profile before optimizing |
| Navigation math delegates distance, destination and flight poses to NavigationForge through Python | Retain delegation; profile interpreter overhead |
| VehicleMotion owns visual smoothing and camera following | Retain presentation responsibility; verify ORC callers |

These are source-level findings, not measured timing results or a complete
cross-repository caller audit. Do not remove APIs or change the standard
map theme based on this table alone. Native architecture and size actions
in Forge CI 0.11.1 are advertised but unimplemented; track generic support
in Forge CI rather than adding EarthForge-specific audit tooling.

## Source audit: geographic model and cartography

Inspection of src/geography/features.cpp, src/backends/maplibre/geography.hpp,
src/layers/boundary_geometry_builder.cpp and src/datasets/geojson_boundary_provider.cpp
establishes the following additional boundaries.

- geographic_draws resolves default road colors, integer-zoom widths, visibility,
  extrusion and ordering. Its default freeway RGB is 0xefb674. Isolate this
  experimental cartographic policy from independent geographic queries.
- publish_geography reconstructs a MapLibre GeoJSON feature collection from
  decoded features, converts radians to degrees, splits line paths and replaces
  the native source. Do not use this as the normal MapLibre base-map path.
- Geography builds a latitude-sorted envelope index with prefix maximum north
  bounds. The zoom overload returns envelope candidates. The Nearby overload
  measures geometry directly. Neither performs routing.
- Boundary geometry builds shared edges by exact normalized endpoint matching.
  It is not a general topology repair engine. Retain explicit emphasis and
  disputed-boundary policy; compare ORC callers before consolidating.
- State polygons and boundary line snapshots are distinct representations for
  containment and presentation. Review repeated parsing and storage, but do not
  delete either representation solely because both originate from GeoJSON.

These findings are source inspection, not measured performance or proof of
upstream equivalence. No implementation is cleared for deletion.

## From offline data to two views

The core accepts applications' own attributed features without GDAL, a
database or a graphics SDK. Use the optional vector adapter for trusted
MVT archives. This example runs on an application loading thread. Dispatch
each publication to the corresponding renderer's owning thread.

```cpp
#include "earthforge/datasets/vector_pack.hpp"
#include "earthforge/geography/repository.hpp"
#include "earthforge/interfaces/renderer_if.hpp"

using namespace earthforge;

auto load_view(FeatureRepository& repository, GeographicPoint target,
               std::stop_token stop) {
    auto visible = neighbourhood(target, 14, 2);
    return repository.request(std::move(visible), stop);
}

void publish(RendererIf& view, std::shared_ptr<const Geography> snapshot) {
    if (snapshot && !view.set_geography(std::move(snapshot)))
        throw std::runtime_error("Shared geography unsupported");
}
```

Construct a long-lived repository with
`FeatureRepository repository(open_vector_pack(file, "regional", checksum, credit))`.
Call `load_view` once, poll its future without blocking the render loop, and
pass the resulting shared pointer to `publish` for both views. Continue
using `Scene::render` for entities and the existing overlay stack. Pass
`nullptr` to `set_geography` to release a view's snapshot. Check
`capabilities().geography` before publishing. Query `style_support` after
publication for available properties. Snapshot replacement changes the
set of supported feature groups.

Each repository owns one serialized worker and one provider. The worker
processes up to 32 queued requests of up to 4096 visible and 4096 prefetch
keys each. A stop request cancels publication cooperatively. Driver calls
must finish before cancellation takes effect. A cancelled request normally
returns null. Missing coverage yields an empty or partial snapshot. Each failed
load gets one immediate retry. Failed entries never enter the negative
cache. A mixed request can return healthy tiles. When all available tiles
fail, the future propagates the error and the viewer retains its last
accepted geography. It retries a stationary view after one and two seconds.
A changed center cancels the old request and resets that allowance. Prefetch runs after visible publication,
yields between tiles and tolerates missing or unreadable speculative tiles.
Destruction stops the worker and joins before provider release.

The in-memory LRU retains positive and negative results, with a default
64 MiB estimated decoded payload budget per repository. A zero budget disables
retention. Active snapshots, index storage, transient parsing and GPU resources
are outside that budget. Each source revision invalidates the repository's
cache. Keep an archive immutable while open. Reopen with the new checksum
after deployment. The demo uses file size and modification time for its
process-local namespace and disables disk caching.

## Features and queries

- Roads retain source tags, name, reference, classification, bridge, tunnel,
  layer and surface where supplied. Clipped fragments have tile-scoped keys.
  A fragment ID can change with tile level or deployment. Geographic display
  data provides no guarantee of routing connectivity or turn restrictions.
  Navigation mathematics and routing remain outside this repository.
- `retain_boundaries` accepts the existing attributed, shared-edge snapshot.
  `retain_states` preserves Census polygon parts, holes and original properties
  for containment queries without redrawing both sides of a shared border.
  Country and province line sources alone cannot establish containment.
- Buildings have an outer ring and optional courtyard rings. Roof and bottom
  are metres relative to local ground. The optional ground reference is metres
  above the WGS84 ellipsoid. `retain_buildings` adapts existing absolute base
  and roof heights. The MVT adapter treats height as reported and render_height
  as estimated. It preserves available level counts, materials and roof tags.
  It leaves unknown elevations unset and never invents a roof height.
- Applications can publish custom points and lines using `CustomFeature`,
  source attributes and an existing semantic paint group. All coordinates
  are WGS84 longitude then latitude in radians. Pre-split building polygons
  at the antimeridian for portable rendering.

Construct a `Geography` with a vector of retained leases to combine sources.
For example, use `Geography scene({retain_boundaries(snapshot), retain_states(documents)})`.
Keep each source's attribution accurate. Identical credit strings are combined
once. Query results retain their tile leases.

| Query | Meaning |
| --- | --- |
| `scene.query(bounds, zoom, MapFeature::freeway)` | Indexed envelope intersections at an inclusive minimum and exclusive maximum level |
| `scene.nearby(point, 500.0, zoom)` | Candidates inside a spherical search envelope, requiring a distance refinement for exact proximity |
| `scene.containing(point, zoom)` | Even-odd point-in-ring coverage for buildings and jurisdiction polygons, including shared edges |

The latitude index uses sorted lower bounds and cumulative upper limits.
Longitude intervals support antimeridian wrapping. Containment uses straight
segments in locally unwrapped longitude and latitude. These operations are
for display geometry. They are unsuitable for legal boundary determination.

## Rendering and level of detail

The default MapLibre pack path retains native vector tile rendering. When
supplying shared roads and buildings, open the pack with
`open_map_pack(root, true)` to omit corresponding native paint layers in the
in-memory copy. Keep the existing political overlay or supply equivalent
shared border strokes once. The viewer keeps the original administrative
overlay and disables vector boundary ingestion to avoid duplicates.

MapLibre uses a separate persistent geographic source with line, point,
fill and extrusion passes. The globe adapters use the existing OSG scene
and per-engine geodetic projection. Adjacent strokes with identical paint
share a drawable. Roof polygons use odd-winding tessellation for holes.
Both backends keep static content when the camera moves within the same
LOD and the snapshot and effective style remain unchanged. Publishing a
new snapshot or changing shared paint can rebuild the geographic collection
or globe drawables. Dynamic entity updates reuse the independent source
groups. Direct GPU presentation and the native context lifetime are unchanged.

The shared defaults draw motorways and trunks from zoom 2, primary roads
from 8, secondary and tertiary roads from 10, residential roads and buildings
from 12.5, and paths and service roads from 14. Known spans extrude at zoom
14. Lower levels use footprints. Globe buildings with unknown ground use
the reference ellipsoid for presentation. MapLibre uses ground-relative
extrusions. Terrain sampling, detailed architectural roofs, textured facades,
interiors, mesh stitching across tiles and 3D Tiles streaming remain future
work. Shared line styling uses integer zoom width samples. Native casings,
dashes, label placement and rendering order can differ between backends.

## Optional data adapter and derived cache

Enable `EARTHFORGE_ENABLE_VECTOR_PACK` to link `earthforge_vector` with SQLite,
zlib and nlohmann/json. The default decoder for this target uses the private
protozero reader. See [offline provisioning](native-infrastructure.md#optional-mvt-archive-decoding).

The pinned MapLibre source lists protozero and vector-tile submodules.
Its verified export omits the reader headers. The linked MLT archive
implements a different tile format. Depending on renderer internals would
couple standalone decoding to one SDK build. vtzero 1.1.0 (BSD-2-Clause)
offers a portable, header-only MVT visitor over protozero. Its geometry
cursor deliberately narrows invalid accumulated coordinates to int32.
Enforcing our limits before that step would require extra traversal or a
fork. We use protozero 1.8.0 directly for protobuf wire traversal and packed
values. It borrows message views and adds no generated code or linked
runtime. EarthForge owns MVT schema validation and command handling, so
updates must include malformed-input and specification fixtures. Distribute
the BSD notice and the Apache-2.0 terms for the Folly-derived varint code
in `third_party/protozero`. The viewer package includes both.

For a trusted immutable archive, a bound SQLite query converts XYZ to TMS
with `row = 2^z - 1 - y`. The statement owns the blob until conversion ends.
The provider accepts plain bytes or one complete gzip member. Limits are
8 MiB compressed, 16 MiB plain, 256 layers, 50,000 source features, two
million tag and geometry integers, 50,000 source and emitted parts combined
and a 16 MiB metadata copy allowance. These are separate limits. Temporary
vectors and allocator overhead add to process memory. Coordinates accumulate
in signed 64-bit storage with a magnitude limit of 2^24 tile units.

MVT v2 layers supply their own extent E (default 4096). X increases east
and Y south. Clip buffered geometry in tile coordinates before converting
`u = (x + local_x/E)/2^z`, `v = (y + local_y/E)/2^z` to WGS84 radians
`lon = π(2u - 1)`, `lat = atan(sinh(π(1 - 2v)))`. Lines split at disconnected
runs. Positive signed area starts an exterior and negative area appends a
hole. Rings close explicitly. Rectangular ring clipping does not repair
self-intersections or split every disconnected intersection of a concave
footprint. Check these cases against real data before release.

Typed scalar fields normalize to locale-independent text for the existing
attribute map. The classifier retains transportation, boundary and building
semantics. Enable `VectorOptions::points` for custom POI points and
multipoints. Other layer schemas are validated and filtered. An optional
`VectorTiming` records the last lookup status, dataset revision, address,
compression and reason. Read it only after serialized access completes.
Keep precise addresses and deployment identifiers out of shared logs.
Unsupported versions and malformed payloads throw. Missing coverage or
cancellation returns no tile. An empty tile is a successful lookup.

For national archives use `open_vector_pack(file, id, checksum, credit, true)`
wrapped in `generalized_corridors`. At missing levels 2 and 3 the provider
reads at most 16 level-4 children per request, retains motorway and trunk
fragments and thins intermediate vertices in projected space. Endpoints,
metadata and attribution survive. No coverage is fabricated if children
are absent. Regional-only archives remain usable.

Persistence is opt-in. Pass a trusted, dedicated, single-writer cache directory
outside all packs as the second argument to `generalized_corridors`. Use a
different directory per source. The derived JSON cache is keyed by provider
revision, policy version and XYZ. Supply an actual deployment checksum for
persistent use. Files publish by same-directory rename after a complete
write. The cache covers only derived corridor tiles. Operators own disk
cleanup and access permissions. The SDK never writes to its source archives.

## Maintainer validation

Qualification is pending. Preserve OSM attribution and ODbL obligations,
applicable Census and Natural Earth credits, and the SDK notices. Review
SQLite symbol resolution with MapLibre's bundled archive and confirm that
ordinary vector rendering has no direct GDAL dependency. Use a provisioned
quality environment. Preserve any local timestamp correction before syncing.
Stop for an unfinished merge or overlapping local changes.

```bash
if ! git rev-parse -q --verify MERGE_HEAD >/dev/null; then
    git fetch origin &&
    git switch feature/orc-component-migration &&
    git pull --ff-only
fi
```

After successful sync and integration of the reviewed commits, use the
[maintainer capture helper](entities-and-styling.md#maintainer-qualification)
when collecting output. In the existing quality environment run

```bash
export EARTHFORGE_CI_OPTIONAL=1 EARTHFORGE_CI_VECTOR_PACK=1 EARTHFORGE_VENV="$PWD/.venv"
forge-ci doctor && forge-ci validate
```

For an incremental viewer build select one verified preset. Substitute
`viewer-termux`, `viewer-osgearth` or `viewer-cesium` as appropriate.

```bash
preset=viewer-maplibre
cmake --preset "$preset" -DEARTHFORGE_ENABLE_VECTOR_PACK=ON -DEARTHFORGE_GDAL_REFERENCE=OFF &&
cmake --build --preset "$preset" --parallel 2 --target earthforge-viewer vector_pack_test vector_probe &&
ctest --preset "$preset" --output-on-failure -R '^vector_pack[.]'
```

For parity on a GDAL-equipped validation host reuse the navigation tree.

```bash
cmake --preset navigation -DEARTHFORGE_ENABLE_VECTOR_PACK=ON -DEARTHFORGE_GDAL_REFERENCE=ON &&
cmake --build --preset navigation --parallel 2 --target vector_pack_test vector_probe &&
ctest --preset navigation --output-on-failure -R '^vector_pack[.]'
```

The fixtures define expectations independently of GDAL. Compare corresponding
fragment counts, attributes and vertex positions with a tolerance of 1e-10
radians. Inspect differences in ring ordering, clipping and driver coercion
before deciding which result is correct.

Use an immutable pack and locally selected representative XYZ addresses.
Supply a real credit and checksum. The probe repeats each direct provider
lookup 20 times without the repository LRU. Append `--reference` to the
navigation probe for the same inputs. Only native decoding separates
geometry and conversion times. Totals include SQLite and allocation costs.

```bash
"build/$preset/vector_probe" "$ARCHIVE" regional "$REVISION" "$CREDIT" "$Z" "$X" "$Y"
"build/$preset/earthforge-viewer" --backend maplibre --map-pack "$EARTHFORGE_MAP_PACK" \
    --scenario data/detroit.scenario --width 1280 --height 720 --gpu-window \
    --shared-geography --benchmark --seconds 30 --stress-entities 500
```

Compare identical packs, trajectories, viewports, themes and entity counts
on Termux ARM64, Pi 5 and Linux x86-64. Repeat without shared streaming.
Record compiler, GPU, driver, cold and warm runs, peak RSS, CPU, tile and
feature throughput, first accepted snapshot from stream construction,
cache hits and misses, superseded requests, failures and retries. Exercise
rapid camera changes and a stationary failed view. Frame processing and
presentation intervals measure application wall time through presentation.
They do not measure GPU execution alone. Confirm direct swaps, readback
counts, the 16.67 ms frame target, corridor fallback and attribution. Verify
unchanged pack checksums. The viewer requests radius two plus a prefetch
ring through zoom 14. Very wide or tilted views can exceed this window.

## Nearby geometry queries (C++20)

```cpp
// Request source tiles covering the search area through the existing FeatureRepository.
auto snapshot = repository.request(keys, stop).get();
if (snapshot) {
    auto hits = snapshot->nearby({center, 500.0, 10, "cafe", "central"});
    for (const auto& hit : hits)
        consume(hit.feature(), hit.distance_m, hit.tile->dataset_id, hit.tile->attribution);
}
```

Pass `VectorOptions::for_queries()` to `open_vector_pack` with corridors disabled
when constructing the shared provider. This includes native MVT `poi` points.
Only loaded geometry participates, independent of display zoom. Choose source
tiles containing the desired detail. Queries perform no I/O and cache nothing.

Supply WGS84 longitude and latitude in radians and an inclusive radius in metres.
The default limit is 50. Zero returns no hits. Omit either filter with
`std::nullopt`. Category matches a custom category (including `poi`), semantic
feature name such as `freeway`, or source `class` exactly. Name matches a
substring with ASCII case folding.

Distance uses the mean Earth sphere (6,371,008.8 m), nearest points on minor
great-circle segments and the existing even-odd coverage rule for buildings
and political areas. Covered points have distance zero. Heights are ignored.
Segments must have unambiguous endpoints (no antipodal pairs). Search scans
the snapshot and retains at most the requested number of hits. Results sort
by distance, then dataset, layer, source ID and fragment ID. MVT fragments
with the same layer and numeric ID within a dataset collapse to the closest
fragment. Other features use dataset and feature ID. Sources without stable
cross-tile IDs can therefore produce separate hits. Each hit retains its tile
and original attributes after the snapshot is released.
