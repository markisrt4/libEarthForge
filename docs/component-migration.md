# Initial component migration (MAR-122)

Source reference: OpenRoadCode feature/flight-camera at fc93ea03a60c7770a8c8eb09a824b3df26c3c83e.

First slice ports the segment deduplication and maximal nonbranching path algorithm from apps/launchers/state_boundary_overlay.py and bounded snapshot validation from ui/navigation/boundary_overlay_state.py. Core inputs are WGS84 radians with no engine dependencies. Shared edges count distinct regions rather than repeated rings within a region; closed cycles are deterministic. Exact coordinate matching retains the original topology limitation (independently simplified edges may not match). No geographic datasets copied.

## GeoJSON ingestion and styling

Reviewed OpenRoadCode master at `122937cd44fd3a5790bb4cb313849ae3f0bcd5c8`, including
`apps/launchers/state_boundary_overlay.py`, `ui/navigation/boundary_overlay_state.py`,
`frontends/web/cesium/boundary_overlay.js` and their Python and JavaScript regression cases.
See the [upstream MIT notice](OpenRoadCode-LICENSE). The optional parser is
[nlohmann/json](https://github.com/nlohmann/json) (MIT), supplied by the host.

Link `earthforge_geojson` and supply UTF-8 file contents in order from
`us_state_boundaries.geojson`, `world_country_boundaries.geojson` and
`ca_province_territory_boundaries.geojson`. The caller owns asset selection and credit.
To reproduce ORC's presentation with those assets, use

```cpp
earthforge::GeoJsonBoundaryProvider provider({
    states_json, countries_json, provinces_json,
    "Natural Earth 5.1.2 (public domain) · U.S. Census Bureau 2024 cartographic boundaries",
    earthforge::StateEmphasis{"26", "Michigan"}
});
earthforge::BoundaryLayer layer;
layer.replace(provider.load());
```

- Each document must be a nonempty FeatureCollection. Supply WGS84 longitude then latitude in degrees. Ingress converts numeric pairs to radians and ignores trailing ordinates. No reprojection or navigation calculations occur.
- World LineString and MultiLineString features with FEATURECLA equal to `International boundary (verify)` form the first group. All others form the disputed group. Both must be present.
- Polygon and MultiPolygon rings must cover the 50 reviewed Census GEOIDs exactly once per state. Only shared edges form the third group. Optional emphasis adds the selected state's complete outline. Omit emphasis for no highlight. Canadian lines come last.
- Invalid input raises `std::invalid_argument` before layer replacement. Use trusted offline assets sized for memory. Parsing materializes JSON before applying presentation limits.
- Backends should display the snapshot credit and apply ground clamping, sRGB color, opacity, pixel width and dash mask from the common style. Emphasis retains category-specific dashes.

Synthetic cases cover the ordered groups, conversion, shared edges, emphasis, invalid input and stroke values. Maintainer validation with original assets remains pending, including ORC's 17 Canadian paths and geographic extent checks. No data redistribution rights are assumed.

## Renderer and camera contracts

Reviewed `protocols/map_renderer/README.md` at the same OpenRoadCode master
revision. The core now separates immediate map view requests, actual view
readback and frame submission. See [ownership and units](architecture.md#frame-and-camera-ownership).
The offline `renderer_contract` fixture covers invalid and unsupported camera
requests, viewport validation, capability rejection, stroke and credit delivery,
and clearing. It requires no native graphics libraries. No backend or transport
has been connected. Maintainer execution is pending.

## Vehicle presentation

Ported ORC vehicle_motion.hpp, vehicle_follow.hpp and component cases at the
revision above. The caller supplies monotonic seconds and SI telemetry.
Smoothing uses a 0.25 s time constant, predicts for up to 1.5 s at speeds
of at least 1.5 m/s and snaps at 75 m. Heading loss clears orientation.
Following changes only the center. Gestures and manual commands suspend it
until explicit resumption. No authoritative navigation state is written.

The optional Python bridge uses libNavigationForge geospatial.py at
`4d72114cda3f6f62634d88a32cb40a79f6fc68a0`. Rescaling distances by the
ratio between its mean radius and ORC's 6378137 m visual radius preserves
ORC arc lengths on screen. The host owns interpreter startup and shutdown
and must allow the rendering thread to acquire the GIL. Python errors
propagate to the host. The default test uses a synthetic equatorial double.
The optional test exercises the actual provider in an embedded interpreter.

## Overlays and offline assets

Shared state draws on ORC aircraft_style.hpp, poi_hover_hit.hpp, route_overlay.js
and poi_overlay.js. Replace complete WGS84 snapshots on the owner thread.
A completed route suppresses maneuver display. POI hits resolve only against
current full IDs. Aircraft scale stops are stored in metres with altitude
reference kept explicit. UI labels, vendor images and terrain sampling remain
host or backend work. Catalog resolves regular files in a stable, trusted local
tree. Higher priority wins within a kind, then ascending ID. The catalog
does not download, decode or redistribute imagery, terrain or buildings.

## ORC host handoff

`EARTHFORGE_ENABLE_ORC` adds `earthforge_orc` with nlohmann_json 3.10+.
The host filters multipart framing and topic, then passes map.command JSON
to OrcPresentation::command. Supported commands are set_camera, set_center,
set_zoom, set_pitch, set_bearing, set_position and set_follow. Unsupported
requests return false for host handling. Call gesture on direct input, advance
once per frame and display its returned marker. Publish nonempty feedback on
map.camera.changed. No feedback is produced before a camera command. The
latest actual view is sampled at most once per 0.05 s after a publication.
Delivery, replay, shutdown and other commands remain with ORC. No ORC files
or live endpoints are used by the synthetic integration fixture.

Use `apply_orc_overlay` for set_route, set_aircraft and set_poi_results.
A Feature or FeatureCollection updates just that layer. Empty collections
clear it. This follows ORC route_geojson_mapper.py and aircraft_overlay.py.
One route LineString, POI points with string IDs, aircraft points and a
single optional trail per ICAO are supported. The adapter converts legacy
heading and altitude fields immediately and leaves the altitude reference
unknown when the wire format does not specify a datum. Route planning
summaries remain with the host. Unrecognized geometry returns false.

## Vehicle marker

The supersampled 64×64 split-tail marker comes from ORC vehicle_marker.hpp
at the master revision above. The shared geometry and pixel regression cases
retain the upstream MIT attribution. MapLibre applies map-relative symbol
rotation. The globe viewers rotate a camera-facing quad relative to the
current bearing. Zero heading means north. Absent heading selects the
outlined position dot from vehicle_style.hpp.

### Catalog-backed boundary input

Use read_boundary_documents with the three local catalog IDs and optional
state emphasis to load UTF-8 assets. Credits are joined once each in input
order. The provider enforces the presentation credit limit without truncation.
The synthetic CTest fixture writes only to its designated build-tree directory.
