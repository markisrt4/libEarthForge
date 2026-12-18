# Generic entities and runtime styling

MAR-122 targets source compatibility during qualification. Recompile C++ consumers
against these headers because scene storage, primitive layout and the renderer
vtable changed. Keep the pinned native SDKs. No map pack migration is needed.

## Submit a track

Use one render thread. The host owns clocks, dispatch and synchronization.
The registry owns reports, selection, icon pixels and history. It has no worker
thread. Store an ID across updates and reacquire borrowed views after mutation.

```cpp
#include "earthforge/scene/scene.hpp"

using namespace earthforge;

void publish(Scene& scene, double now_s, GeographicPoint fix) {
    auto& tracks = scene.entities();
    if (!tracks.due("station-7", now_s)) return;
    Entity report;
    report.id = "station-7";
    report.label = "Station 7";
    report.position = fix;
    report.altitude = EntityAltitude{120, AltitudeReference::ellipsoid};
    report.update_hz = 5;
    report.timestamp_s = now_s;
    report.layer = 3;
    report.history_limit = 128;
    tracks.update({&report, 1});
}
```

Use WGS84 east longitude then north latitude in radians. Use metres with a
declared altitude reference. Only ellipsoid heights can drive globe elevation.
Heading increases clockwise from north, pitch up and roll right side down.
All timestamps use the same monotonic epoch in seconds. The nominal frequency
drives the optional due check. Direct batch updates accept irregular arrivals.
Duplicate IDs in one batch, stale reports, unknown icons and invalid poses
reject the batch before publication. Equal times correct the latest report.

Register artwork once with `register_icon` and set `Entity::icon` to its key.
Use north-up, tightly packed premultiplied RGBA8 rows from the top left.
An empty icon draws a circle. Use `select`, `show`, `show_layer`, `remove`
and `clear` on the registry. Layer numbers sort ascending within the shared
entity group. MapLibre draws lines, circles and symbols in separate passes.
Picking follows the common primitive order and uses circular marker bounds.

Call `sample(now_s - delay_s)` before rendering to interpolate between the
two most recent reports. The delay is a host choice. Longitude, heading and
roll take the short arc. Endpoints clamp, discrete values switch at the new
report and altitude interpolation requires matching references. Use
`set_history` with automatic history disabled for independent trail sampling.
Use `CameraControls::track_entity` and `advance_entities` for ground tracking.
A missing or hidden track holds the last camera position. A successful pan
suspends tracking. Submit with `Scene::render` or `RendererIf::render_entities`.

Legacy snapshots remain independent. The aircraft and vehicle layer names
alias the entities and foreground groups to preserve existing layout arrays.
Keep IDs distinct when mixing generic and legacy content. The adapters in
`scene/entity_adapters.hpp` copy SI poses. The viewer preserves recorded input
and the aviation flight camera adapter. Keep ORC transport, follow policy and
flight parity tests until downstream qualification and approval.

## Edit a live map

```cpp
#include "earthforge/interfaces/renderer_if.hpp"

bool customize(earthforge::RendererIf& renderer) {
    using namespace earthforge;
    auto theme = Theme::preset(Palette::Night);
    theme.set(MapFeature::water, {.rgb=0x173e60, .opacity=0.9});
    theme.set(MapFeature::primary, {.width_px=3.5}, 10);
    theme.set(MapFeature::labels, {.visible=false});
    theme.set(MapFeature::labels, {.visible=true}, 8);
    return renderer.set_theme(theme);
}
```

Query `style_support(feature)` after the first frame. Before native layers
exist it reports no support. The renderer retains a copy even if `set_theme`
returns false. Supported fields apply at the next submission. Inspect
`StyleSupport::accepts` for each stop when partial application is undesirable.
Thresholds are inclusive steps at zoom 0 through 32. Properties inherit
independently. Width is in logical pixels up to 1024, opacity ranges from 0
to 1, and RGB uses straight sRGB. Copy `renderer.theme()`, edit, then resubmit.
Reset one property across all stops with `reset(feature, StyleProperty::color)`,
one feature with `reset(feature)`, or all overrides with `reset()`.

TechForge uses the tuned pack and shared boundary defaults. Night, Daylight,
Tactical and Minimal supply editable overrides. The optional
`earthforge/layers/theme_json.hpp` adapter supplies `export_theme` and
`import_theme`. Export stores resolved preset rules plus edits. Import builds
a new value and throws on schema or range errors. Example version 1 document

```json
{"version":1,"rules":[{"feature":"primary","zoom":8,"width_px":3,"rgb":16755200}]}
```

| Backend | Runtime semantic styling | Entity presentation |
| --- | --- | --- |
| MapLibre | Recognized schema-2 line, fill, extrusion, background and text layers support color, opacity and visibility. Width applies to lines. Missing features report unavailable. | Ground-projected circles, heading-rotated artwork and captions when glyphs exist |
| osgEarth | All runtime map properties unavailable | Point fallback, ellipsoid elevation, trails |
| Cesium Native globe | All runtime map properties unavailable | Point fallback, ellipsoid elevation, trails |

Terrain is reserved in the public vocabulary. Current packs supply no terrain
paint layer. Native hillshade visibility can be changed when present. Map
label styling targets base-map text. Entity captions depend on pack fonts.
Body pitch and roll are retained for consumers and flight cameras.

MapLibre binds setters to the current native layer generation and keeps
original expression values for reset. It compares effective paint each frame.
Property edits and zoom changes leave the renderer, style and persistent
sources in place. Boundary geometry replacement and group reordering can
still regenerate the style. The next submission rebinds the active theme.
Image registration and source updates use the existing context. GPU window
presentation retains its direct swap and has no new pixel readback.

The pack reader changes only its owned style copy. Primary, secondary,
residential and service/path opacity multipliers are 0.76, 0.62, 0.48 and
0.36, including numeric outputs of zoom interpolation. National motorway
layers may start at zoom 2. Their existing filters, widths and colors remain
intact. Coverage depends on the national tiles. Regional packs never acquire
a fabricated national source. International boundary defaults and the
existing framebuffer color handling are unchanged.

## Maintainer qualification

Run from the repository in Bash with the documented quality environment.
The helper captures stdout and stderr in temporary storage, displays them,
copies output after completion and preserves the command status. Review
diagnostics for sensitive paths or location information before sharing.

```bash
earthforge_sync() {
    if git rev-parse -q --verify MERGE_HEAD >/dev/null; then
        echo 'Resolve the existing merge before switching.' >&2
        return 1
    fi
    git fetch origin &&
    git switch feature/orc-component-migration &&
    git pull --ff-only
}
earthforge_capture() (
    log=$(mktemp "${TMPDIR:-${PREFIX:?Set TMPDIR or PREFIX}/tmp}/earthforge.XXXXXX") || exit 1
    trap 'rm -f -- "$log"' EXIT
    status=0
    "$@" >"$log" 2>&1 || status=$?
    cat "$log"
    forge-clipboard <"$log" || termux-clipboard-set <"$log" || true
    exit "$status"
)
earthforge_sync &&
source .venv-quality/bin/activate &&
export EARTHFORGE_CI_OPTIONAL=1 EARTHFORGE_VENV="$PWD/.venv" &&
earthforge_capture bash -c 'forge-ci doctor && forge-ci validate'
```

On the provisioned native validation host repeat with
`EARTHFORGE_CI_NATIVE=maplibre earthforge_capture forge-ci validate` for the
native layer regression. Use the same procedure for osgearth and cesium
with their matching verified SDKs. On the Termux device use the functions
above with the existing viewer preset and SDK.

```bash
earthforge_sync &&
earthforge_capture bash -c 'cmake --preset viewer-termux && cmake --build --preset viewer-termux --parallel 2' &&
earthforge_capture bash scripts/viewer-termux.sh --gpu-window --theme-editor --touch-controls --lead-hz 20 --relay-hz 5
```

```bash
for n in 100 1000 5000; do
    earthforge_capture env EARTHFORGE_PROFILE_SUMMARY=1 bash scripts/viewer-termux.sh \
        --gpu-window --benchmark --seconds 30 --stress-entities "$n" || break
done
```

Compare identical datasets, trajectories, resolution and driver. Record first
frame, warm median/P95/P99, CPU, RSS, swaps, source skips, reloads and stability.
Check the 16.67 ms budget, zero GPU-window readback and unchanged style reload
count during edits. Exercise multitouch pan, pinch, twist, tracking loss,
all presets and reset. Compare road classes at zoom 2, 4, 8 and 14, with and
without national tiles. Validate color fidelity on hardware. Require maintainer
acceptance before changing OpenRoadCode or retiring compatibility paths.
