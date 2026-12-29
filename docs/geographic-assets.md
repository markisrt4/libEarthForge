# Geographic asset architecture

The [asset builder](../tools/asset_builder/README.md) is a standalone Python
producer. Its catalog records immutable roots. The native library reads
trusted files directly and keeps geographic snapshots independent of graphics APIs.
No calls from the builder into vehicle UI or navigation services are required.

## Ownership and data flow

1. Geofabrik selection and verified downloads provide PBFs. A local raster or a
   supported provider supplies imagery or source elevations. Keep attribution
   and license evidence with every derivative.
2. Processing writes a sibling staging directory. Source caches survive retries.
   Validation precedes activation by rename. Staging and output must share a
   filesystem. A successful build produces one asset category per version.
3. Consumers can register roots or open them directly. ORC keeps vehicle paint,
   presentation, application overlays, startup and deployment. Its wrapper in
   `feature/earthforge-asset-consumer` resolves the existing navigation data root.
   Keep the full ORC root for the existing vehicle deployment. An individual
   EarthForge asset version cannot replace the complete ORC release.
4. NavigationForge consumes PBFs separately for routing. It owns Valhalla
   configuration, graph builds and validation. Forge CI owns the native gates.

## Manifest contract, version 1

`earthforge.json` contains a schema number, id, inputs and artifacts.
The schema number is 1. The id is the lowercase SHA-256 of the UTF-8 encoding
of Python JSON serialization of inputs with sorted keys, compact separators,
ASCII escaping and nonfinite values disallowed. Array order matters.

| Field | Meaning |
|---|---|
| inputs.algorithm | Processing revision, currently 1. Bump for changes that alter generated semantics |
| inputs.config | Dataset name, category, provider, provider revision, attribution, license and applicable coverage, datum, levels, dimensions or zoom settings |
| inputs.output | Format identifier, CRS and applicable tile scheme, height units and row order |
| inputs.sources | Ordered local filenames and SHA-256 values. No absolute source root |
| inputs.receipts | For staged acquisition, source dates, URLs, aligned crop specs, byte counts and hashes. Omitted for local files and direct image or elevation service calls |
| artifacts | Relative file path to size in bytes and lowercase SHA-256. Covers every file except earthforge.json. Links are rejected |

The producer derives identity from build inputs independently of Git history,
creation time and scheduling. Direct service builds rely on an operator-supplied
source revision. They do not establish a historical provider snapshot. Change
the revision to distinguish acquisitions. Tool versions outside the pinned
image are not automatically fingerprinted. Checksums detect corruption and do
not authenticate a publisher.

### Standalone vector styles

For a vector specification, optionally set `"style": "maps/styles/local.json"`.
Place this file and its GeoJSON alongside the specification using the same
relative paths as in the pack. Keep only PBFs in `sources`. For example,

```json
{
  "version": 8,
  "sources": {
    "base": {"type": "vector", "url": "maps/vector/vector.mbtiles"},
    "edge": {"type": "geojson", "data": "maps/boundaries/edge.geojson"}
  },
  "layers": [
    {"id": "streets", "type": "line", "source": "base", "source-layer": "transportation"},
    {"id": "border", "type": "line", "source": "edge"}
  ]
}
```

The builder copies one JSON file under `maps/styles` and nonempty GeoJSON
FeatureCollections under `maps/boundaries`. Use normalized pack-relative
paths with forward slashes. Each source has exactly the two fields shown.
Only background layers may omit a source. Sprites, glyphs, imports and
remote URLs are unsupported. Layer order, filters and paint expressions pass
through to MapLibre. The offline checks do not validate backend expressions.

Layout 2 writes one TMS archive at `maps/vector/vector.mbtiles`.
The manifest records the style path in `inputs.config.style` and SHA-256
values by relative path in `inputs.style_files`. Changing either the style
or its data requires a new output directory. Supply attribution and license
covering all inputs. Display the returned credit with the map.

Run `earthforge-assets validate ROOT` before mounting immutable data.
It checks identity, file hashes and asset contents. Native
`open_map_pack(ROOT)` checks declared paths, sizes and the SQLite header,
resolves local URLs and returns dataset metadata. It accepts other declared
archive paths and returns empty style text for unstyled standalone packs.
A legacy `build-manifest.json` takes precedence and retains ORC source
names and shared-layer filtering. Keep legacy and standalone roots separate.

A distributable ZIP has an adjacent `.zip.json` descriptor with schema,
kind, coverage, archive basename, bytes, sha256 and build_fingerprint.
A legacy ORC schema-1 ZIP descriptor can identify a standalone pack. Its
geographic bounds are compared at installation when present. Existing ORC
schema-2 build manifests and individual pack manifests are read in place.
Leave their keys and directory names unchanged.

## Spatial and native contracts

GeoJSON and legacy bounds are WGS84 longitude-first degrees on disk. Convert
to radians for native geometry. Elevations are metres with an explicit source
datum. Web Mercator pyramids use 256-pixel TMS rows on disk. Public tile keys
use XYZ rows from the north. Source grids preserve their endpoint lattice.

* **Vectors.** A complete ORC root goes through `open_map_pack`. A validated
  standalone EarthForge vector version can go through `open_map_pack(root,true)`
  with viewer options `--map-pack ROOT --shared-geography`. It supplies no
  style or boundary replacement. The viewer keeps its configured boundary
  directory. FeatureStream reuses the existing immutable MBTiles provider,
  MVT decoder, FeatureRepository, cancellation, retry, warming, LRU and
  shared geometry path. The ORC national overview uses Census attribution.
  See [shared geography](shared-geography.md) for build flags and counters.
* **Terrain.** With EARTHFORGE_ENABLE_GEOJSON, the earthforge_geojson target
  includes `open_terrain_pack`. Supply the directory containing manifest.json,
  a unique dataset id and optional HeightConversion. Validate first with the
  CLI. The loader trusts that validation and checks bounds, dimensions and
  sample ranges on read. The provider samples 33×33 grids over XYZ extents,
  prefers finer eligible levels, caches eight child grids per instance and
  returns no tile for incomplete coverage or cancellation. Only the literal
  datum WGS84 ellipsoid passes through. A conversion callback must explicitly
  recognize any other datum and return ellipsoid metres or no value. The
  renderer does not automatically mount these grids. Native sampling does
  not implement the Python sampler's full seam blending.
* **Imagery.** `earthforge-assets scene ROOT NEW_DIRECTORY` generates a
  local.earth scene and returns the credits the host must display. The
  adapter probes GDAL inputs, references pyramid MBTiles directly and
  uses a georeferenced VRT for bounded single images. It writes outside
  the dataset. The viewer accepts `--backend osgearth --earth-scene PATH`.
  GDAL access and XML generation are distinct from graphics qualification.
  Confirm driver and codec availability in the actual SDK before deployment.
  The optional online-world example is unchanged.
* **Buildings.** Existing vector extrusions and ORC JSON building packs have
  different representations. The optional earthforge_geojson target exposes
  `load_building_tile(directory, dataset_id, tile_id)` for a validated
  adaptive cell. It produces a FeatureLease with footprint rings, inner
  courtyards, height provenance and part flags. Placeholder and outline-only
  heights are excluded from extrusion. Use the shared Geography snapshot
  path for presentation. Automatic camera scheduling of these cells is pending. A future 3D Tiles exporter must preserve footprint holes, parts,
  attribution and vertical placement and pass a native tileset test. Do not
  present an ORC manifest as tileset.json.

No new graphics support is asserted for MapLibre, OSG, osgEarth or Cesium
Native solely from a successful file check. See the [branch ledger](geographic-migration.md)
for remaining work and retained source implementations.

## Installing imagery for streaming

Keep schema-1 ORC imagery packs intact under the imagery root, `map-packs/`
or `maps/3d/packs/`. The manifest bounds and pixel dimensions determine
coverage, sampling and decoded size. No regional naming convention or
prebuilt overview is required.

### Manifest compatibility

New plans use versioned earthforge- identifiers for terrain, paged terrain,
imagery, pyramids, buildings and search. GeoJSON and MVT MBTiles retain their
interoperable names. The old orc- identifiers and terrain-index-1 are deprecated
for writing. Validation hashes the original inputs before interpreting aliases.
Keep installed manifests unchanged. Generate into a new directory to obtain
a canonical identifier and new content identity. Payload schemas are unchanged.
