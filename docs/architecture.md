# libEarthForge architecture (foundation design)

## Shared mathematics

MathForge Geodesy supplies Web Mercator projection, spherical segment distances
and wrapped bounds. EarthForge assigns XYZ indices, clips vector fragments,
fits camera views and selects terrain samples. Corridor thinning retains its
finite machine-pole ordinate because the unclipped projection rejects poles.
Radius queries use spherical-cap envelopes. Ranked proximity scans all retained
entries because a minor arc can extend beyond its vertices’ latitude range.

MathForge Core interpolates signed longitudes. Vehicle smoothing reduces the
heading difference before applying the response so opposite headings retain
their turn direction. Statistics computes nearest ranks. MapLibre retains the
first 18,000 warm samples for ranks and accumulates mean and peak over all
warm samples.

## Responsibility layers

```text
OpenRoadCode and other consumers
            |
  Public C++ SI domain contracts
            |
  Shared scene, geometry, layers, presentation camera,
  boundaries, dataset metadata, diagnostics
            |
      RendererIf + capability reporting
       /          |          \
  MapLibre     osgEarth     Cesium Native
  backend      backend       backend + separate GL renderer
```

The common core must not link against MapLibre, osgEarth, Cesium Native, GLFW, ZeroMQ, or application-specific frameworks. Optional backends may own graphics contexts and native resources according to their engine's requirements.

The optional `earthforge_geojson` adapter owns input documents and exports its nlohmann/json dependency for public coordinate decoding. It normalizes WGS84 positions before shared topology processing. The adapter and `BoundaryLayer` call the same snapshot validator. Renderers will consume validated paths and resolve `boundary_style(kind, emphasized)` without parsing datasets. The offline renderer contract test uses a fake backend to exercise these paths.

The existing ORC MapLibre executable is production-adjacent functionality: extract it incrementally while retaining its current host lifetime, message replay, event semantics, deployed styles and tile formats. ZeroMQ belongs in an optional transport adapter. Do not remove ORC's implementation before acceptance.

## Dependency direction

- `libMathForge` v0.2.0 supplies mandatory verified native mathematics.
- `libNavigationForge` owns routing and navigation policy outside the renderer.
- `libEarthForge`: scene representation, presentation motion, cameras, overlays and rendering.
- `OpenRoadCode`: application state and composition; vehicle, route and flight control; UI presentation-unit conversion.
- `libSDRForge`, `libWeatherForge`: external domain data sources.

## Units

All physical domain data is SI. Latitudes, longitudes, bearings and rotations are radians, distances and altitudes are metres. External non-SI format normalization happens at ingress. Only UI converts internal SI for user display. Vendor APIs can require representation conversion at adapter boundaries; it must never leak into shared contracts. See [units](units.md).

## Backends

- **MapLibre Native**: existing ORC road/satellite map; first extraction candidate.
- **osgEarth**: investigate a native globe with terrain/imagery and runtime OpenGL profile compatibility.
- **Cesium Native**: tiles/terrain/content streaming library, **not** itself an OpenGL rendering engine; a native graphics implementation is a separate scoped part of the prototype.

Each backend advertises supported geometry, layer types, camera modes, offscreen/headless support and GL/ES compatibility. Do not choose the winner without repeatable Pi5/VM benchmarks.

## Extraction gates

1. Confirm ORC source inventory, dependencies, licenses, dataset formats and regression-test coverage.
2. Agree on stable SI domain interfaces and backend feature capability reporting.
3. Add common border/geometry vertical slice with fixtures and negative tests.
4. Adapt MapLibre without changing ORC protocol/behavior; obtain maintainer-run validation.
5. Prototype osgEarth and Cesium Native, benchmark equivalent workloads.
6. Migrate and de-duplicate only when maintainer accepts behavior and performance.

## Frame and camera ownership

A host creates a ready `RendererIf` on its rendering thread. The concrete backend
owns its context-specific resources and drains pending work before destruction.
A successful `render` acknowledges submission only. It gives no guarantee about
GPU completion or delivery of a legacy ORC command. Frame inputs expire on
return. A backend retaining data must copy it. Null and empty layers clear both
geometry and attribution. Unsupported styled boundaries reject the whole request.

`camera()` exposes an optional borrowed `CameraIf`. Its first supported mode is a
surface-centered map view with a dimensionless zoom level referenced to a
512-pixel Web Mercator world at level zero. Bearing is clockwise from local
true north and pitch increases from nadir toward the horizon. Angles are radians.
The common contract accepts finite bearings including negative values. Backends
may reject unsupported zoom, center or pitch without changing the current view.
Read the actual view after gestures. Reading never sends a new request.

The host retains follow policy and transport scheduling. A future ORC adapter
must preserve the explicit-command startup gate, latest-view replay, feedback
interval of 0.05 s and suppression of feedback loops. Globe flight poses,
interpolation and legacy degree conversion remain separate migration work.

## Dynamic scene handoff

A host combines the return value from OrcPresentation::advance with current
aircraft, POIs and route state in an OverlaySnapshot. Overlays::replace checks
the complete snapshot before committing. RendererIf::render borrows the
validated layer and resolves it into ordered point and line primitives.
A backend lacking overlay_primitives rejects nonempty overlay requests
before submission. See [native capabilities](native-backends.md).

## Scene and camera controls

Scene owns validated boundaries and overlays. Load via BoundaryProviderIf.
A failed load preserves the last geometry and credit. Clearing removes both.
The host samples vehicle motion, publishes overlay state, calls
CameraControls::advance with that snapshot and submits Scene::render.
Use one follow controller per camera. Hosts using OrcPresentation can leave
its follow mode disabled when CameraControls owns tracking.

CameraControls adapts ORC camera_controls.js to a ground-target map camera.
Orbit retains the surface target. Absolute tilt clamps to the host limit.
The host converts gestures to ground metres before pan. The controller rotates
screen-relative displacement by the bearing and uses the supplied
destination operation from `MotionMath`. A successful pan suspends tracking. Aircraft tracking
locks onto a WGS84 ground position by ICAO and holds the last view while the
target is absent. This is a map view, without a free-flight altitude model.

Use RendererIf::capabilities to discover layer support and output modes.
A non-null camera exposes CameraIf::limits for inclusive zoom, absolute latitude
and tilt ranges. Finite requests outside those ranges return false before
the backend mutates its view. CameraControls clamps tilt to the lower of the
host and camera limits. Orbit and pan preserve the remaining pose fields.

## Flight and scene extensions

The flight adapter follows OpenRoadCode controllers/adsb/aircraft_camera_controller.py
and frontends/web/cesium/aircraft_camera.js at fc93ea03a60c7770a8c8eb09a824b3df26c3c83e.
Use track_flight once per frame with elapsed seconds since mode entry and
`native_flight_view`. EarthForge computes chase, orbit and cockpit poses with MathForge.
Orbit retains ORC's 430 m horizontal offset, 315 m rise and 32 s period. Chase
uses a 180 m default range. True course falls back to heading.
Cockpit requires heading, roll and pitch. Missing attitude is reported explicitly.
Only ellipsoid heights can drive an eye pose. Terrain, mean sea level and
pressure conversions require an authoritative provider upstream. Flight is
available on both globe adapters. MapLibre returns unsupported. Restore the
retained map pose with set_view(view()) when leaving flight.

LayerLayout orders boundaries, routes, POIs, aircraft and the vehicle. Hidden
layers retain state. Single-layer updates preserve unrelated storage. Track
updates retain at most 256 ground positions by default. The ORC adapter accepts
explicit altitude_m and altitude_reference, plus heading, course, pitch and
roll with _rad or _deg suffixes. Ambiguous dual representations are rejected.
Paired longitude seam vertices keep paths and picks local at the antimeridian.

Scene::pick and hover use the host's projection into top-left framebuffer pixels.
The host returns null for clipped or occluded points. Hit tests use screen-space
centerlines and circular marker bounds, including gaps in a dashed stroke.
The frontmost visible feature wins. The host controls camera projection and
occlusion. Rendering counters measure host submission time and source vertex
storage, excluding GPU memory, driver work and asynchronous completion.

TerrainProviderIf, ImageryProviderIf and BuildingProviderIf return independently
owned attributed XYZ tiles with a shared WGS84 extent and cooperative cancellation.
Coverage may cross the antimeridian. Format decoders, caching and engine-specific
tile streaming remain outside these contracts.

## Shared viewer and graphics ownership

The ORC review found reusable controller behavior, MapLibre build settings and
boundary data. Its GLFW application, command server and window lifetime belong
to ORC. EarthForge uses a single SDL2 event thread and one backend per process.
The host handles keyboard, mouse and touch input, advances a fixed-step scene
and presents the current frame. A slow frame delays playback. It never skips a
recorded sample. Continuous movement invalidates the view on every tick.

| Existing owner | Viewer use and lifetime |
|---|---|
| Catalog, GeoJsonBoundaryProvider, BoundaryLayer | Resolve local data and credits, normalize once, retain split paths for the scene lifetime |
| Scene and Overlays | Maintain a route, a bounded aircraft trail and a vehicle across ticks |
| CameraControls and CameraIf | Apply screen-relative movement and tracking with one zoom scale and backend limits |
| RendererIf and RenderStatistics | Cache one route by value across submissions, count both strokes and report submission health |
| MapLibre | Own the offscreen context and run loop. The host copies borrowed RGBA into one reusable SDL texture |
| Globe adapters | Use an OSG embedded graphics window in a current host GL context, or open their own window for benchmarks |

Only CPU geometry crosses the shared interface. The viewer releases renderers
and textures before their contexts, the window and SDL. The navigation runtime
outlives the loop. GPU handles stay within one compatible context. Screen-space
dash distances depend on the camera and are recomputed by the globe renderer.

## Build and runtime boundary

The [shared SDK lifecycle](native-infrastructure.md) separates the networked
producer, immutable artifacts, offline consumers and viewer deployment.
The [native globe path](native-qualification.md) records the verified OpenSceneGraph
manifest in osgEarth's identity. Both use one locked Ninja lifecycle. CMake
selects the same OSG prefix for EarthForge and the osgEarth consumer probe. Application
configuration checks content and compiler compatibility before loading vendor
configuration. A platform or recipe change selects another artifact directory.

The [standalone asset builder](geographic-assets.md) plans operations, verifies
source and derivative identities, and publishes versioned assets under a lock.
Applications choose datasets and own activation. Backend-neutral scene specifications
allow imagery-free scenes and discovery of verified installed datasets. Scene
intent does not imply support for every layer in every backend.

Existing ORC tools/map_builder deployments remain read-only inputs.
The EarthForge map-pack adapter
reads the deployed schema, relocates the approved offline sources and keeps the
builder's basemap layers. EarthForge supplies the common overlay geometry and
credits. No navigation service, ORC checkout or container daemon participates
in the viewer loop.

## Generic scene and runtime map styles

[Entity and style contracts](entities-and-styling.md) describe the independent
track inventory, legacy adapters, zoom rules and native binding lifetime.
Generic rendering shares the ordered primitive, picking and seam handling
paths. Each backend advertises map support by feature and property. The
application owns theme persistence and chooses when to sample a live feed.

## Retained geographic features

[Shared geography](shared-geography.md) separates attributed immutable
feature tiles, asynchronous repository ownership and per-view native
resources. Multiple renderers can retain one snapshot. Dynamic entities and
the legacy boundary overlay retain their existing independent lifetimes.

## Regional imagery

osgEarth reserves one small world base separately. Each view update gives
one quarter of the remaining decoded budget to a regional fallback. The
catalog ranks intersecting regional images by visible overlap, then proximity
to the requested sampling interval, decoded bytes and stable ID. A gap clears
the fallback. Detail selection uses the remaining bytes and slots. Layers
compose from coarse to fine regardless of preparation order.

For images larger than 16 MiB decoded, the catalog also indexes a separate
2048 × 2048 fallback identity. GDAL generates it only on admission. Source
metadata stays unchanged even when both versions are resident. Reservations
remain charged until cancellation or layer retirement completes. GDAL translation
checks cooperative cancellation through its progress callback; a driver may still
need to finish an uninterruptible read. Request diagnostics report the selected
asset and approximate view angular sampling intervals and estimated decoded
bytes. Preparation reports actual source and output raster dimensions and elapsed
time. These are not GPU texture dimensions or proof of displayed tile resolution.
Cancelled requests are distinguished from failures.

## Independent browser consumer

The [CesiumJS runtime](browser.md) consumes geographic snapshots over
same-origin HTTP. Its optional Python adapter uses the asset builder's
read-only catalog, SI state and tile readers. The browser owns Cesium
resources. Applications own interaction policy and messaging. Neither
the adapter nor the JavaScript tests participate in native builds.

## Test dependencies

[GoogleTest and GoogleMock](googletest.md) are private to test executables. The production package exports no test framework targets.

## Viewer asset discovery

The viewer owns [path selection](viewer.md#installed-assets-and-launchers).
Road validation asks the same binary for `--backend osgearth --print-road-archive`
before opening SDL. Only the selected file path goes to stdout. Discovery
validates filesystem access and leaves provenance, coverage and schema
checks to the existing pack and catalog readers.

## Globe camera coordinates

The map camera passes its WGS84 ECEF eye in metres to MathForge for geodetic
latitude. The terrestrial solver stops when the latitude update is below
`1e-13` radians, with a limit of 20 updates. Last-bit differences from the
former five updates are possible. Globe keeps `atan2(y, x)` for longitude
to preserve both signed antimeridian endpoints and the polar meridian.

For horizontal radii below `1e-8` m, MathForge snaps latitude to a pole.
Inside the sphere of radius equal to the WGS84 semi-minor axis, five updates
can differ from convergence and MathForge rejects radii below half that axis.
Globe retains the original five updates in both regions and on solver rejection.

MathForge returns ellipsoidal altitude. Globe still measures eye height from
the backend's projected zero-height point along its projected vertical for
terrain clearance. The same spatial reference controls orientation and
handedness. Stroke tessellation reuses the signed longitude delta and keeps
its existing chord intervals, linear latitude steps and original endpoints.

## Geographic presentation and transport

VehicleFrame combines WGS84 position and optional heading. VehicleMotion samples
that pose using injected MotionMath. VehicleFollow owns camera tracking and
gesture suspension. Aircraft and trails remain typed overlay data with styling
and camera controls independent of transport. Hosts own telemetry and lifecycle.
Use earthforge/datasets/geojson_coordinates.hpp with nlohmann_json for CRS,
point and path decoding. The application maps feature properties to Overlays.
EarthForge::ORC remains deprecated pending application qualification.
