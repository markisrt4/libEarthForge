# EarthForge geographic assets

Use Python 3.11 or later. Put this directory on PATH or invoke
`tools/asset_builder/earthforge-assets` directly from the repository root.
Normal inventory, registration, archive handling and validation use the standard
library. The selector needs curses. No rendering SDK or ORC checkout is required.

For a self-contained first build, run from the repository root with an unused
output directory. This is also the default fixture for the manual workflow.

```sh
tools/asset_builder/earthforge-assets generate tools/asset_builder/tests/fixtures/boundaries.json build/example-boundaries
tools/asset_builder/earthforge-assets validate build/example-boundaries
```

## Adopt an existing dataset

The root is the directory above `maps/`, a single pack directory, or a paged
terrain installation with `active/catalog.json`. The registry is a separate file.
Use a trusted, stable filesystem tree. Do not update SQLite files while they are open.

```sh
earthforge-assets inventory "$DATA_ROOT"
earthforge-assets import "$DATA_ROOT" --catalog "$CATALOG"
earthforge-assets status --catalog "$CATALOG"
earthforge-assets validate "$DATA_ROOT"
```

Inventory prints relative paths and inferred types. Import records the absolute root
in a sorted JSON array. Neither operation relocates files or writes into the dataset.
Status rediscovers those roots. Registration is not a validation result. For an
old ORC build the adapter checks the schema-2 envelope, discovers sources, vector
and overview MBTiles, GeoJSON, search SQLite, glyphs, styles, 3D packs and local
map-packs. It ignores Valhalla. Select independent legacy pack roots explicitly
for installations outside this layout. Paths resolving outside a root are rejected.
Keep legacy identifiers unchanged.

Validation checks SQLite integrity, MVT samples, search schema, GeoJSON collection
structure, pack checksums and declared limits. Source PBF presence, style and glyph
discovery alone do not certify source content or a usable style. Set
`EARTHFORGE_VECTOR_TILE_FULL_SCAN=1` to scan all vector tiles. The default sample
limit is 2000, adjustable via `EARTHFORGE_VECTOR_TILE_SCAN_LIMIT`.
No release profiles, routing graphs or display capabilities are certified by this command.

## Select and acquire

```sh
earthforge-assets list --index "$CACHE/index.json"
earthforge-assets tui --index "$CACHE/index.json" --selection "$CACHE/selection.json"
earthforge-assets download --index "$CACHE/index.json" --cache "$CACHE" "$REGION_ID"
```

The first list fetches the Geofabrik index. The TUI saves accepted IDs and
preserves the last selection on cancellation. Download takes one or more IDs or --selection with the saved JSON file.
Parent and descendant selections cannot overlap. Curl resumes partial transfers.
The Geofabrik MD5 checks transport integrity. Osmium checks the downloaded PBF
before it replaces the cached source. For offline generation specify existing
files directly. Download dry runs need a cached index.

## Build a terrain dataset

Example JSON for a small local, single-band, georeferenced DEM in metres.
Replace the sample provenance with the actual source declaration.

```json
{
  "dataset": "sample-relief",
  "type": "terrain",
  "bounds_deg": [0, 0, 0.1, 0.1],
  "sources": ["dem.tif"],
  "provider": "local-dem",
  "revision": "survey-1",
  "attribution": "Synthetic survey",
  "license": "CC0-1.0",
  "vertical_datum": "orthometric",
  "units": "m",
  "levels": [[1, 33, 0], [2, 65, 8]],
  "maximum_zoom": 16
}
```

```sh
earthforge-assets generate spec.json "$NEW_ROOT" --jobs 2 --dry-run
earthforge-assets generate spec.json "$NEW_ROOT" --jobs 2
earthforge-assets validate "$NEW_ROOT"
earthforge-assets export "$NEW_ROOT" "$DIST/sample.zip"
earthforge-assets install "$DIST/sample.zip" "$OTHER_ROOT" --coverage sample-relief
```

Each level specifies divisions per axis, samples per side and minimum zoom.
The example emits one coarse tile and four finer tiles. Each grid includes its
endpoints. Rows run north to south. GDAL warps to WGS84 with half-pixel padding,
bilinear resampling and explicit no-data rejection. Files must cover all requested
samples. Missing heights fail the build. Completed tiles remain available for retry.
A mosaic has at most 64 grids of 2–129 samples per side. Alternatively specify
`spacing_m` for approximate ground spacing at the midpoint using 129-sample grids.
For coarse surveys set `partitions` to a positive integer and use one level.
Each axis is subdivided into that many mosaics. The catalog supports 4096 total
grids, 64 entries per requested page and eight decoded grids in cache.

The Python `TerrainMeshSampler.from_pack(path)` samples one mosaic using shared
dyadic vertices, bilinear interpolation and edge blending. Heights retain their
source datum. The reference height is for relative relief. Never use it as a
geoid correction. No automatic orthometric-to-ellipsoid conversion is performed.

## Providers and formats

All specs require dataset, type, provider, revision, attribution and license.
Local source paths resolve relative to the specification. Supply ordered
`sources` for local data. Omit them for the network adapters below.
Bounds use west, south, east, north in WGS84 degrees. Split crossing extents.

| Type and provider | Additional settings and result |
|---|---|
| terrain, usgs-3dep | Explicit bounds inside the contiguous US envelope. ImageServer sample checks reject missing, duplicate or mixed-datum data. Actual USGS coverage can be smaller |
| terrain, usgs-dem | Staged USGS files. Set product to `National Elevation Dataset (NED) 1/3 arc-second` or `National Elevation Dataset (NED) 1 arc-second`, crop_pixels from 2 through 4096, units and vertical_datum |
| imagery, usda-naip | US NAIP via Planetary Computer. Set crop_pixels, bounds_deg, minimum_zoom and maximum_zoom. Dated source selection, transient retries and checksummed crop reuse |
| imagery, usgs-naip-export | Set bounds_deg and image_size such as [2048,1536]. Requires Pillow with WebP. Sixteen resumable exports, transparent gap masking and 10% minimum usable pixel fraction |
| imagery, local provider | One or more georeferenced rasters. Supply bounds_deg or a polygon path to a GeoJSON Polygon geometry, plus minimum_zoom and maximum_zoom (0–18). GDAL reprojects to Web Mercator, preserves alpha and creates WebP MBTiles with average overviews. max_tiles can lower the 100000 tile limit |
| vector or search, local OSM | PBF files. Overlapping regions merge via Osmium history and time-filter. Tilemaker produces regional MVT. Search produces POI, street, address and place tables |
| buildings, local OSM | PBFs plus bounds_deg. Osmium extracts smart multipolygons. Schema-3 packs retain holes, parts, height evidence and ODbL attribution |
| roads, US Census | One TIGER/Line 2026 Primary Roads ZIP. GDAL, Lua and Tilemaker produce us-freeways.mbtiles |
| boundaries, local provider | Nonempty GeoJSON FeatureCollections with unique filenames. Supply longitude-first WGS84 input |

US products offer no general global coverage guarantee. Check provider rights,
dates and native resolution before use. For OSM data retain © OpenStreetMap
contributors and ODbL 1.0. Zoom and sample counts describe output density,
not source accuracy.

For example, a local imagery specification can use the following fields.

```json
{
  "dataset": "sample-imagery",
  "type": "imagery",
  "provider": "local-camera",
  "revision": "survey-1",
  "license": "CC0-1.0",
  "attribution": "Synthetic survey",
  "sources": ["ortho.tif"],
  "bounds_deg": [0, 0, 1, 1],
  "minimum_zoom": 8,
  "maximum_zoom": 10
}
```

## Recovery, packaging and automation

Use one writer per output and registry. The managed cache serializes writers.
Keep scratch space available in
TMPDIR. Staging beside the destination allows same-filesystem rename. Jobs default
to one and are capped at the smaller of 16 and the CPU count. This sets concurrent
source crops and terrain tiles. GDAL and Tilemaker also have their own memory costs.
Progress goes to stderr and JSON results to stdout. Ctrl+C requests interruption.
Workers already in a network request may wait for timeout.

Repeat the same generation command to validate and reuse a completed version or
resume a terrain build. Staged crops and NAIP overview tiles are separately cached.
A failed final MBTiles conversion must restart. Increment the source revision for
a new acquisition and write to a new root. Use --force to bypass partial output
for a new build. It preserves cached sources and never deletes installed data.
The command `earthforge-assets update OLD_ROOT spec.json NEW_ROOT` reuses a matching version in place and builds a separate version for changed inputs. Register the new version after checking it. There is no automatic active-root swap.

Export is explicit. Keep the .zip.json descriptor beside its ZIP, verify it comes
from a trusted source and choose a new installation directory. Limits are 2048
members and 4 GiB compressed and unpacked. Larger datasets should be registered
in place. The descriptor is not a digital signature.

Use the manual geographic-assets workflow for reviewed specs on Ubuntu.
It restores managed work by plan and source identity and optionally checks a ZIP round trip. It does not upload
a release. The runner installs GDAL, Pillow and Osmium. Tilemaker jobs use
the separate builder image. Use build-image.sh with Docker for the heavy
toolchain. The base and archive snapshot follow the native lock while the
Tilemaker commit is in toolchain.lock. Set EARTHFORGE_CA_BUNDLE for a host trust
bundle behind a managed HTTPS proxy. Bind input files read-only and a separate
writable output directory. On Debian, Ubuntu or Termux lightweight commands
can run directly. Use a Linux build host where GDAL or Tilemaker is unavailable.

[Manifest contract and native access](../../docs/geographic-assets.md) ·
[Migration inventory](../../docs/geographic-migration.md)

### Geographic planning API

From the repository root, use the same validated inputs as generation. The
planner only reads local files. It never calls acquisition, generation or SDKs.

```python
from pathlib import Path
from tools.asset_builder.builder import derivatives, generate

inputs, _ = generate.plan(Path("vector.json"))
report = derivatives.plan(
    [inputs], ["maplibre", "osgearth", "cesium"],
    installed=[Path("installed/vector")], operation="render",
)
```

Omit `installed` for an empty inventory. Each requirement specifies one
representation. Use `capabilities.resolve(backend, kind, format, operation)`
to check a path before requesting it. Operations distinguish shared geometry
and native rendering from mesh preparation, HTTP overlays and scene export.
Implementation means the pinned integration has a code path. Hardware,
drivers, dataset schema and build features still need qualification.

`required` groups adapters by derivative and reports missing or reusable
representations, including the selected root, original manifest ID and stored
artifact bytes when available. `unsupported` records each excluded adapter,
support status and reason. The planner never infers a converter or estimates
unknown output sizes. Strict terrain requires explicit WGS84 ellipsoid heights.
Static crop IDs flagged `pending_receipts` identify requests only. Replan with
acquired inputs when installed snapshots disagree.

`identities.identify(inputs)` hashes provider revision and source checksums,
then geographic constraints, then the complete versioned conversion recipe.
Source order matters for overlapping rasters. Supply tool versions in
`tool_versions` when known. Aliases normalize for planning only. Existing
schema-1 IDs remain hashes of the original inputs. Older roots without input
evidence remain readable through the catalog but cannot prove exact reuse.

### Planning and verified reuse

Run from the repository root. JSON is the default. Use `--human` for text or
`--json` for explicit JSON. Repeat `--backend` and `--installed` as needed.

```sh
cli=tools/asset_builder/earthforge-assets
spec=tools/asset_builder/tests/fixtures/boundaries.json
"$cli" capabilities --human
"$cli" capabilities --backend maplibre --kind terrain --format terrain-rgb
"$cli" identities "$spec"
"$cli" plan "$spec" --backend maplibre --backend cesium --use-cache --human
"$cli" generate "$spec" build/example-boundaries --use-cache
"$cli" identities build/example-boundaries
"$cli" plan "$spec" --backend osgearth --installed build/example-boundaries
"$cli" cache inventory --human
"$cli" cache verify
```

Planning reads existing inputs without downloading, creating cache directories
or changing access records. Pass multiple spec paths to combine requirements.
The default operation is render. Use `--operation export-scene` for existing
imagery export paths. Inspect the unsupported list for reasons and status.
Missing entries are requirements, not instructions to run an unverified conversion.

Generation and update keep their existing behavior unless `--use-cache` or
`--cache DIR` is selected. The same flags enable cache lookup in plans.
Cache maintenance accepts `--cache DIR` or defaults to EARTHFORGE_CACHE_ROOT,
then XDG_CACHE_HOME/earthforge, then the user cache directory under
~/.cache (Library/Caches on macOS). Use explicit writable mounts in OCI.
Keep local inputs available for checksumming. Increment revisions when remote
sources change, and specify tool versions in the spec when they affect output.

The earthforge-assets-v1 directory stores source snapshots and verified crops,
processed datasets before style assembly, final derivatives and recoverable
work. Direct service imagery and terrain are cached through raster processing.
Keys cover input identities, algorithms, configuration and toolchain pins.
Style-only changes can reuse processed geometry. A caught interruption can
checkpoint terrain, overview tiles or crops. Other interrupted steps restart
from the last sealed layer. Force bypasses managed reuse for a new output.

Use a trusted POSIX filesystem supporting shared/exclusive directory locks and
atomic rename. Ordinary scratch work uses TMPDIR. Publication stages on the
destination filesystem. Inventory reports logical payload bytes, which can
count hard-linked immutable cache files twice. Published outputs are detached
copies. Verification checks receipts and hashes. A corrupt payload stops reuse.
To remove one managed entry use its exact layer and key from inventory.

```sh
"$cli" cache clean --layer "$LAYER" --key "$KEY" --confirm
```

Cleanup excludes installed outputs, distribution archives and the independent
download directory. There is no automatic eviction. Root test discovery uses
`pytest -q tools/asset_builder/tests`.
