# Retained geographic features

MAR-122 adds a shared, read-only scene for cartographic geometry. Two views
can hold the same tile leases and use different cameras, themes and native
graphics resources. No renderer has to own the geographic repository.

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
returns null. Missing coverage yields an empty or partial snapshot. Errors
propagate through the future. Prefetch runs after visible publication,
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

Enable `EARTHFORGE_ENABLE_VECTOR_PACK` to link `earthforge_vector` with
GDAL 3.1+ including MVT, SQLite3 and the existing nlohmann/json package.
Use verified dependencies already available in the selected environment.
This option is off by default. No native rendering SDK rebuild is required.

The adapter opens the trusted local SQLite file read-only with immutable
semantics. XYZ requests are converted to TMS rows. Decoding uses GDAL virtual
memory, including gzip input, with explicit X, Y and Z. Coordinates pass
through Web Mercator metres to WGS84 radians at ingress. The schema mapping
recognizes transportation, boundary and building layers. Plain and gzip MVT
are supported by design. Other encodings and custom field schemas need their
own providers. Keep untrusted databases outside this interface.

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

## Static review and qualification

Static review covered coordinate conversion, XYZ inversion, read-only open,
cache ownership and shutdown, attribution, shared-edge queries, threshold
changes, native resource lifetime and default-path compatibility. No build,
test, validation script, formatting check, benchmark or hardware run was
performed. Confirm GDAL driver availability and SQLite symbol compatibility
in the selected SDK combination, especially with MapLibre's bundled SQLite.
Review source data terms before distributing a derived cache. Preserve
OpenStreetMap attribution and ODbL obligations and applicable Census and
Natural Earth credits. GDAL uses an MIT-style license, SQLite is public
domain and nlohmann/json uses MIT. Check enabled GDAL driver dependencies
and OSG notices for packaged distributions.

Use the Bash functions and safe branch sync in
[maintainer qualification](entities-and-styling.md#maintainer-qualification).
With the quality environment active on a provisioned host, run

```bash
earthforge_sync &&
export EARTHFORGE_CI_OPTIONAL=1 EARTHFORGE_VENV="$PWD/.venv" &&
earthforge_capture bash -c 'forge-ci doctor && forge-ci validate' &&
EARTHFORGE_CI_VECTOR_PACK=1 earthforge_capture forge-ci validate
```

For native checks set `EARTHFORGE_CI_VECTOR_PACK=1` together with
`EARTHFORGE_CI_NATIVE=maplibre`, `osgearth` or `cesium` on the appropriate
provisioned host. Reuse the existing incremental viewer preset. For example,
on a Termux host already provisioned with the optional dependencies, run

```bash
earthforge_sync &&
earthforge_capture bash -c 'cmake --preset viewer-termux -DEARTHFORGE_ENABLE_VECTOR_PACK=ON && cmake --build --preset viewer-termux --parallel 2' &&
earthforge_capture bash scripts/viewer-termux.sh --gpu-window --shared-geography --theme-editor
```

Compare the same route, viewport, theme and 30-second stress runs with and
without shared streaming. Record first frame, frame percentiles, CPU, RSS,
GPU swaps, readbacks and source changes. Test missing national coverage,
rapid panning, cancellation, fractional zoom thresholds, building holes,
unknown heights, border visibility, independent simultaneous views and credit
display. Check pack checksums before and after. The viewer uses the center
tile plus a two-tile radius and one prefetch ring, with source zoom capped
at 14. Very wide or tilted views may exceed that window. Verify coverage
and the 16.67 ms frame target on each target before enabling by default.
