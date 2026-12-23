# Offline CesiumJS consumer

The [example](../browser/index.html) uses classic scripts, a local CesiumJS distribution
and the shared synthetic GeoJSON square. From the repository root with Python 3.11+
and an existing unpacked SDK, run

```sh
python3 -m browser.serve --cesium "$CESIUM_BUILD"
```

Set `CESIUM_BUILD` to the directory containing Cesium.js, Assets, Workers,
ThirdParty and Widgets. Open http://127.0.0.1:8080/ and check the outline,
centre marker, orbit and credits with external networking disabled. No token,
package install, native compilation or JavaScript build is involved. Native
CMake has no dependency on this directory.

## Mounts

Repeat `--pack PATH` for immutable, previously validated [asset versions](geographic-assets.md)
or individual manifest directories. Use one terrain source, one tiled building
pack, one vector database and any number of imagery and boundary layers.
Use `--roads FILE.mbtiles` for a separate OpenMapTiles database. Supply
`--reference FILE.png` for the optional global Natural Earth fallback and
water mask if the SDK lacks NaturalEarthII or contours are enabled.
Keep original credits and licenses with the installed assets. Use trusted,
read-only roots for the server lifetime. Metadata may contain credit HTML.

`browser.serve.Assets.mount(path)` uses the shared builder inventory,
state serializers and pack loaders. It checks dataset identity and delegates
payload checks to the readers. It assumes prior full artifact validation.
`get(request_target)` returns a MIME type and bytes. `handler(assets)` adapts
it to Python HTTP. Register trusted static files before starting workers.
The example binds loopback only. Requests select registered files or checked
tile keys. Dataset directories, source manifests and SQLite files have no
public mount. Keep the SDK and application on the same origin.

| GET route | Contract |
| --- | --- |
| /scene.json | Layer documents with origin-relative URLs, credits and WGS84 bounds in radians |
| /data/images/N, /data/boundaries/N | Original image or GeoJSON |
| /data/imagery-detail/N/z/x/y | XYZ image, transparent for missing coverage |
| /data/roads/z/x/y | XYZ roads and places in longitude-first radians |
| /data/tiles/id/buildings.json, /data/tiles/id/imagery.jpg | Shared map tile documents and optional image |
| /data/terrain-mesh/z/x/y | 33×33 geographic grid, north first, two level-zero columns |
| /data/terrain-page/z/x/y, /data/terrain-chunk/key | Bounded geographic page and checked source samples |

## Browser API

Use the script order in the example. The host supplies Cesium, a container
and a scene. Configure `CESIUM_BASE_URL` before loading Cesium.js.

```js
const scene = await (await fetch('/scene.json')).json();
const app = await EarthForge.create('map', Cesium, scene, {
  onError: console.error, onStatus: console.info
});
const track = app.follow({label:'Sample', distance_m:800, offset_m:2});
track({longitude_rad:0, latitude_rad:0}, true);
app.controls.pitch(1);
track(null, false);
app.destroy();
```

- The returned owner exposes the Cesium viewer and its entities collection.
  It releases owned controllers and the viewer on destroy. Independently
  created overlays belong to the host. Destroy them before the viewer.
- Follow accepts WGS84 longitude and latitude in radians. True preserves
  current heading, pitch and ground range with a 50 m minimum. False moves
  only the marker. Null hides it. The offset is metres above displayed
  ground. Invalid coordinates return false. The host decides when to follow.
- Camera options under `camera` include `pitch_step_rad`, `maximum_tilt_rad`
  and `pan_step_fraction`. Use `controls.pan(right,up)` in screen-relative steps.
- Optional handles include `buildings.show`, `buildings.update()`,
  `roads.roadsVisible`, `roads.placesVisible`, `terrain.setVisible(viewer,bool)`
  and `terrain.setScale(viewer,1..4)`. Call `refreshGround()` on buildings and
  roads after changing relief. Source datum metres are displayed relative
  to a local reference. Never use these heights for navigation.
- For custom composition load individual scripts. `EarthForgeBoundaryOverlay`
  takes a viewer, `EarthForge.boundaries(featureCollection,credit)` and Cesium.
  `EarthForgeLocalBuildings`, `EarthForgePoiOverlay` and `EarthForgeRouteOverlay`
  support direct geometry, selectable markers and route graphics. See their
  [executable examples](../browser/js/unit_test). `EarthForgeMapLayers` takes
  a viewer, scene and action-keyed controls with enabled, disabled, label
  and toggle(). Terrain cues and hillshade are opt-in. Imagery pyramids set
  Cesium's shared per-server request limit to six.

## Provenance and parity gaps

Adapted from markisrt4/OpenRoadCode commit
`769bc3b097d7ff3956f933fbf7b7ba67f694f127` under the
[MIT license](OpenRoadCode-LICENSE), copyright 2026 Mark G. Russell.
Sources include frontends/web/cesium and its tests, apps/launchers/local_road_overlay.py,
its tests and ui/navigation/road_overlay_state.py. Distribute the license
with copies. CesiumJS and geographic data retain their own notices.

The host owns UI, messaging, selection events, position updates and policy.
The example omits combined national and detail catalogs, automatic regional
database switching, camera framing for unbounded catalogs, and full native
MapLibre styling. The road decoder targets transportation, transportation_name
and place layers. Boundary loading reads whole line or polygon collections.
Paged terrain uses the first grid's reference height. Browser/WebGL appearance,
hardware performance and downstream integration require local qualification.

Run `node --test browser/js/unit_test/*.js` and `python3 -m pytest browser`
for offline regressions. Browser tests use Cesium doubles. Verify actual
tile traffic, attribution, layer visibility and camera movement with local packs.
