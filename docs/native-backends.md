# Offline native boundary prototypes

Each backend is opt-in. Provide the dependencies locally. These source references
identify the API revisions reviewed, without fetching packages or asserting
binary compatibility. Use a separate process for each graphics stack.

| Option | Target and factory | Host requirements |
|---|---|---|
| EARTHFORGE_ENABLE_MAPLIBRE | earthforge_maplibre, make_maplibre | MapLibre Native 10453c1ec49199931c3860dd35e8da858ba2a7b4, nlohmann_json 3.10+, desktop GL headless backend |
| EARTHFORGE_ENABLE_OSGEARTH | earthforge_osgearth, make_osgearth | osgEarth 161f3b30e690822daa54d381bb4b2d7fd6adbc25 with osgEarth::osgEarth, OpenSceneGraph 3.6+, window system |
| EARTHFORGE_ENABLE_CESIUM | earthforge_cesium, make_cesium_native | cesium-native c7d37dbf6f058e601f2a771df0afaac8e305e858 with CesiumGeospatial, OpenSceneGraph 3.6+, window system |

Use `earthforge/backends/native.hpp`. Supply a credit callback that displays the
current attribution and clears it for an empty string. Copy borrowed image and
credit data before returning. Native construction and drawing may throw. Release
the renderer on its owning thread while host resources remain available.

## MapLibre

The [SDK driver](native-infrastructure.md) supplies the verified mbgl-core
target, matching headers, platform definitions and link dependencies.
The headless factory owns its run loop. Use a dedicated thread without another
loop. A platform GL context may still require a display server. Image output
is premultiplied RGBA8. The offline style uses a plain background, GeoJSON
lines and dash lengths in stroke widths. Zoom range is 0 through 20.

The separate MapRendererFrontend extracted from ORC at
122937cd44fd3a5790bb4cb313849ae3f0bcd5c8 retains its MIT notice and latest
update scheduling. A window host supplies the borrowed backend and an
invalidation callback, registers the frontend itself and calls render with
the native context current. The headless path uses MapLibre's own frontend.
No ORC startup, window or transport code has been replaced.

## Globe limitations

The viewers share desktop OpenGL compatibility-profile drawing, a fixed first
viewport and a single-threaded event loop. Zoom range is 0 through 15. Both
approximate local scale at the target. In map mode all three adapters limit pitch to
pi/3 and latitude to the Web Mercator range. The osgEarth path opens an empty
MapNode. CesiumGeospatial supplies WGS84 Cartesian coordinates for a coarse
ellipsoid drawn by OSG. No terrain packs, imagery or 3D Tiles are loaded.
Lines use a 5 m ellipsoid offset. The globe adapters use GLSL 1.30 compatibility
shaders with screen-space arc length and the same dash lengths and duty cycles
as MapLibre. Driver line-width support, antialiasing and terrain contact vary. High zoom needs mesh
refinement and camera-relative vertices. Test GL profile and shader compatibility
on the target machine. Styled boundaries here indicate semantic styling support,
without a claim of pixel parity.

## Shared dynamic primitives

Pass an Overlays object as the third argument to RendererIf::render. The core
resolves route casing, route color, destination and maneuver points, POI hover,
aircraft trails, altitude-scaled aircraft markers and the sampled vehicle.
Each renderer consumes these borrowed primitives in draw order. Vehicle headings use the shared ORC chevron raster with a two-tone dot for missing heading. Other markers use
MapLibre circles or OpenGL points. They represent ground positions and omit
aircraft icons, text labels and native hit queries. Globe markers use known
ellipsoid heights. Tracks lacking a compatible datum and all map-mode MapLibre
markers use surface placement. Trails are ground traces.
MapLibre regenerates style JSON on scene changes. The globe path rebuilds
geometry per frame. Both paths need profiling before production use.

No third-party binaries or data are bundled. Preserve the selected distributions'
notices, including MapLibre Native BSD, osgEarth LGPL, OpenSceneGraph Public
License and Cesium Native Apache 2.0 obligations, before distribution.

## Linux measurement protocol

Enable EARTHFORGE_BUILD_BENCHMARKS and one or more native options. Each
enabled backend produces a separate `earthforge-benchmark-maplibre`,
`earthforge-benchmark-osgearth` or `earthforge-benchmark-cesium` executable. Supply GPU and driver descriptions as two
arguments. These labels are operator-provided. Record host, graphics profile,
driver, swap interval, power mode and revision with each run.

Every process draws the same synthetic grid at 1280×720. Startup includes
backend construction and first frame. After 30 warmup frames, a deterministic
360-frame movement varies position, zoom and bearing. Reported seconds cover
camera update, submission and output callbacks. CPU time covers measured
frames across process threads. Peak resident bytes cover the lifetime so far.
Failed requests and missing credit abort the run. The fixture checks delivery,
not image quality. The runs are manual, excluded from CTest.

MapLibre includes pixel readback. Windowed OSG includes viewer traversal and
swap behavior. Neither matches GPU timestamp queries. These measurements
are useful for regressions within each mode. Before ranking engines, match
output paths, base layers, visual quality, terrain and synchronization, inspect
rendered frames and repeat stability runs on each target. There are no results yet.

## Offline osgEarth vector probe

Build only the excluded target `osgearth_vector_probe` in an existing verified
osgEarth configuration. No arguments checks SDK linkage and OSG zlib registration.
The pinned src/osgEarth/CMakeLists.txt requires SQLite and enables MVT only
when both Protobuf and protoc are discovered. scripts/sdk/osgearth.sh checks
MapNode and the shared library without requiring MVT. Symbol construction
does not qualify graphics, paging or terrain behavior.

Enable EARTHFORGE_ENABLE_VECTOR_PACK for the following offline modes.

- `--fixture` checks plain and gzip MBTiles, XYZ to TMS inversion, missing
  coverage, zoom limits, Mercator profile, layer filtering, motorway class,
  multipart polygons, courtyard and height attributes. It creates a temporary
  SQLite archive and removes it on exit.
- `archive dataset revision credit z x y` takes the same trusted local inputs
  as `earthforge-vector-probe`. Select a known populated XYZ tile from a validated pack.
  EarthForge checks archive access and nonempty provenance and reports bounds
  metadata availability. Only osgEarth decodes the tile. Both survey modes
  count supported and skipped features by layer, geometry and road class,
  with component totals. Homogeneous multipart lines and polygons count
  once per feature. Other transportation geometries are skipped. Invalid
  geometry or no eligible road lines fails the survey. The pinned cursor
  cannot distinguish missing tiles from decode failures. Building field
  counts include numeric render_height and render_min_height when present.
  Polygon support here means schema inspection only.

The pinned MVT.cpp opens SQLite read-only, takes zoom limits from tile rows
and defaults to spherical Mercator. Its profile extent can cover the world
even for regional packs. Keep manifest coverage and attribution with the
caller. The probe does not enable viewer layers.

With VECTOR_PACK enabled, run `earthforge-osgearth-vector-probe --pack ROOT LAT LON ZOOM`
with decimal degrees and an integer tile zoom. This opens the regional archive
through open_map_pack, checks the survey point against declared bounds and
reports observed layers, transportation classes and building attribute names
for one tile. Counts describe that sample only. No national fallback or downloads.

### Regional roads in the asset viewer

Use `--backend osgearth --native-roads` with either `--map-pack ROOT` or
`--road-archive FILE --road-dataset ID --road-revision SHA256 --road-credit CREDIT`.
Supply trusted local data and its actual credit. The viewer accepts the supplied
revision as provenance and does not verify the hash. Optional standalone
`--road-bounds WEST,SOUTH,EAST,NORTH` in degrees supplies missing bounds or
narrows existing coverage. Add `--asset-root IMAGERY` for imagery.
Use the Layers panel to toggle Regional roads independently. The viewer
publishes regional credit while enabled. Shared geography and native roads
are mutually exclusive to avoid duplicate requests. MapLibre is unchanged.

The native pager selects source tile LOD. EarthForge applies the shared
transportation thresholds, color and opacity at that integer LOD, so local
streets start at 13 and service roads and paths at 14. Stroke width follows
the viewer zoom even past the archive maximum. See the [width contract](native-road-performance.md#viewer-pixel-widths).
Missing child tiles can inherit coarser roads through
osgEarth's selector fallback. The source rejects non-Mercator grids and
requires non-wrapping regional bounds. Without GEOS, the native
centroid filter replaces tile cropping and lines crossing the coverage
boundary are omitted. Expect possible gaps along edges.

The pinned tiled compiler creates a plain StyleGroup. A native DrapeableNode
wraps each compiled road tile for surface presentation. Marked bridges and
tunnels are omitted pending vertical placement qualification. Terrain LOD,
exaggeration and building placement remain separate qualification work.

On Debian or Termux, see [installed assets and launchers](viewer.md#installed-assets-and-launchers)
and run `bash scripts/validate_osgearth_roads.sh` for the installed
OpenRoadCode archive. EARTHFORGE_ROAD_ARCHIVE overrides the path and takes
precedence over EARTHFORGE_MAP_PACK. The script computes the archive SHA-256
and uses the existing regional OpenStreetMap credit. Override the dataset
and attribution with EARTHFORGE_ROAD_DATASET and EARTHFORGE_ROAD_CREDIT as
needed. The standalone survey uses Detroit XYZ 14/4412/6061. For a manifest,
set only EARTHFORGE_MAP_PACK as the vector input and optionally pass latitude,
longitude and zoom. EARTHFORGE_ASSET_ROOT is optional in either mode.
Inspect the credit and toggle roads while panning. Exit the viewer to finish.

See the [native road performance audit](native-road-performance.md) for source findings, counters and comparison modes.
