# OpenRoadCode rendering audit — initial source inventory

Review source: `OpenRoadCode` default branch `master` and selected `feature/flight-camera` files (head `fc93ea03a60c7770a8c8eb09a824b3df26c3c83e` at time of review). This is a static source audit only: **no builds, tests, hardware validation, licensing review, or porting occurred**. Update the reference SHA when refreshing the audit.

## Existing native MapLibre rendering

| Source | Current responsibility | Proposed disposition |
| --- | --- | --- |
| `apps/map_renderer/CMakeLists.txt` | C++20 executable; links MapLibre internal static libraries, GLFW, X11, EGL/GL, ZeroMQ, spdlog | Preserve known target, isolate deps behind optional backend |
| `apps/map_renderer/src/map_view.cpp`, `map_view.hpp` | Map observer, window/event loop, pointer hover, resize and map UI | MapLibre backend, window ownership under adapter |
| `map_renderer_frontend.cpp`, `map_renderer_frontend.hpp` | MapLibre renderer front end and update scheduling | MapLibre backend |
| `map_command_server.cpp`, `map_event_publisher.cpp` | ORC ZeroMQ JSON command and event edges | Optional legacy transport adapter |
| `vehicle_motion.hpp`, `vehicle_follow.hpp` | Visual smoothing, position prediction and follow behavior | Candidate common visual-motion and camera presentation |
| `vehicle_marker.hpp`, `vehicle_style.hpp` | Vehicle icon and map style | Share metadata and styling semantics; retain vendor drawing |
| `aircraft_images.hpp`, `aircraft_style.hpp` | Aircraft icons and appearance | Common aircraft-layer contract plus backend imagery |
| `poi_brand_style.hpp`, `poi_hover_hit.hpp` | POI styling/picking | Common feature IDs and picking semantics; backend hit testing |
| `city_weather_style.hpp`, `route_weather_style.hpp` | Weather overlays | Shared feature state; backend layer setup |

Existing protocol documentation: `protocols/map_renderer/README.md` states that ZeroMQ command publication does not acknowledge renderer application; retained presentation replay is necessary. Preserve this behavior while adapting.

## CesiumJS code with reusable semantics

| Source | Reusable logic | Backend-specific logic |
| --- | --- | --- |
| `apps/launchers/state_boundary_overlay.py` | GeoJSON boundary parsing, shared edge classification, segment joining, attribution, emphasis selection | ORC resource path and Michigan preference |
| `ui/navigation/boundary_overlay_state.py` | Immutable bounded, validated `paths_rad` | ORC-specific state contract |
| `frontends/web/cesium/boundary_overlay.js` | Border styles and semantic layer kinds | Cesium entities and Cartesian transforms |
| `road_overlay.js`, `route_overlay.js` | Road/route geometry, labels and states | Cesium data sources and drawing |
| `vehicle_follow.js`, `poi_overlay.js` | Visual following and POI selection semantics | Cesium runtime API |
| `local_terrain.js`, `terrain_cues.js`, `terrain_hillshade.js` | Terrain/height policy candidates | Cesium terrain/overlay rendering |
| `local_imagery_layers.js`, `local_imagery_pyramids.js` | Imagery LOD/coverage candidates | Cesium imagery layer resources |
| `local_buildings.js` | Building metadata and regional selection | Cesium scene resources |

## Shared dataset preparation already in ORC

- `apps/launchers/terrain_mesh_sampler.py`: regional spatial indexing, source priorities, caching and seam blending.
- `apps/launchers/local_terrain_pack.py`, `local_imagery_pack.py`, `local_imagery_pyramid.py`, `local_building_pack.py`: candidate format/loader compatibility adapters.
- `controllers/navigation/virtual_flight_controller.py`: leave application flight inputs/state in ORC; it already delegates mathematical advancement to `navigationforge.flight_simulation.advance_turn`.
- `ui/navigation/map_runtime_if.py`: preserve ORC-owned host lifecycle interface.
- `resources/maps/*boundaries*.geojson`: review actual source licenses, redistribution requirements and attribution prior to bundling.

## Priority extraction candidates

1. **P0 political boundaries**: preserve shared-segment deduplication, state/country separation, path joining and attribution. Make emphasis region configurable. Expose SI radians; normalize GeoJSON degrees at ingestion.
2. **P0 MapLibre backend**: preserve executable, startup, hosted window, navigation style, command replay, picking, and fallback behavior before moving process ownership.
3. **P0 vehicle/flight visual presentation**: preserve 1.5 s prediction cutoff, 75 m snap, and heading-wrap behavior; convert current degree-based legacy ingress to SI-radian domain contract.
4. **P1 road/route/POI/aircraft/weather layers**: share semantic feature geometry and identifiers while preserving backend-specific rendering.
5. **P1 terrain, imagery, buildings**: preserve ORC pack formats, catalog behavior, and reference coordinate frames before any C++ port.

## Outstanding review

- Detailed native MapLibre camera and command/event inventory; styles and datasets deployment paths; source/build dependency and licensing inventories.
- Full Cesium and native feature parity matrix; aircraft camera and label/picking semantics.
- Test baseline and fixtures for each extraction target; physical Pi5/VM stability and performance.
- Validate legal redistribution and source attribution for political boundaries, terrain, imagery and building datasets.
- Evaluate graphics profile and headless/GL ES compatibility for osgEarth/Cesium Native.
- Resolve which geometry/routing functions are already owned by libNavigationForge.

No source has been copied from ORC and no compatibility claims are made.
