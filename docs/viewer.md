# Standalone native viewer

Use Ubuntu 24.04 with Python 3.12+, CMake 3.25+, a display server and SDL2.
Start in the repository root after the [branch synchronization steps](validation.md).
The viewer needs neither Chromium nor an OpenRoadCode checkout.

## Start with one backend

Use the [shared native infrastructure](native-infrastructure.md). On a build
machine with Docker or Podman and Python 3.11+, package one backend at a time.

```bash
python3 -I scripts/native_job.py package --backend maplibre
```

Extract the resulting viewer archive into a dedicated directory on a compatible
Ubuntu host and run `./earthforge-viewer --backend maplibre`. Substitute osgearth
or cesium when selecting the package and launching it. The launcher uses the
bundled offline boundaries. The native job calls `scripts/package-viewer.sh`
and stages the configured MathForge license, manifest and checksum alongside
backend provenance. Python bindings and the asset builder ship separately.
For a complete compatible map pack, pass
`--map-pack /path/to/build-output`. This overrides --boundaries. MapLibre also
loads the local basemap, glyphs and labels. Globe adapters use the pack's
administrative lines. Choose a recording inside the pack coverage.

On an already provisioned development host with the pinned ABI, verified
MathForge SDK, SDL2 and graphics SDK prerequisites, the combined viewer remains available.

```bash
scripts/earthforge-sdk --all &&
cmake --preset viewer-all &&
cmake --build --preset viewer-all --parallel 2
```

Run one command at a time. Close the current window before changing engines.

```bash
build/viewer-all/earthforge-viewer --backend maplibre
build/viewer-all/earthforge-viewer --backend osgearth --width 1600 --height 900
build/viewer-all/earthforge-viewer --backend cesium --software
```

The default 1280×720 window shows a simulated route near the US–Canada border,
vehicle and aircraft. The title reports delivered FPS, camera mode, credits and
capabilities. Software mode requests Mesa via LIBGL_ALWAYS_SOFTWARE. It still
requires a display and working graphics drivers. The globes request desktop GL
3.3 compatibility. Cesium Native supplies WGS84 geometry and OpenSceneGraph draws
it. No imagery, streamed terrain or 3D Tiles are required or enabled.

| Input | Action |
|---|---|
| Left drag or one finger | Pan and suspend tracking |
| Wheel, pinch or minus and equals | Change map zoom |
| Left and right arrows | Orbit the ground target |
| Up and down arrows | Tilt |
| V or A | Return to map tracking of the vehicle or aircraft |
| C, O or K | Chase, orbit or cockpit on flight-capable backends |
| Escape | Close |

## Replay

```bash
build/viewer-all/earthforge-viewer --backend maplibre --scenario data/example.scenario --frames 3
```

Each row is one displayed sample at 60 Hz. Use whitespace-separated vehicle
longitude, latitude, heading, aircraft longitude, latitude, WGS84 ellipsoid
height, heading, pitch and roll. Angles are radians and height is metres.
Lines starting with # are comments. A recording represents one vehicle and
one aircraft. The route follows the vehicle positions. Playback loops and clears
the trail on wrap. Use the same frame count without gestures to compare scene
states. Wall-clock FPS and rasterized pixels can differ. The example is a short
smoke fixture. Omit --scenario for the 30-second demonstration.

The default [data directory](../data/boundaries/README.md) is resolved at
configure time. Use --boundaries DIR after relocation or to supply the same
three filenames, schemas and source credits.


## Installed assets and launchers

The examples use the repository root with an existing SDK, built viewer and graphical session.
Both `scripts/earthforge-ui` and `scripts/runEarthForgeUi.py` link to
`scripts/run_earthforge_ui.py`. The launcher starts the child in the repository
and resolves caller-supplied file and directory arguments before launch.
On Debian with a native osgEarth SDK, export `EARTHFORGE_NATIVE=1` for
configuration, build and launch. Use the same `EARTHFORGE_CPU_PROFILE`
as the installed SDK (default `portable`).

```sh
scripts/earthforge-ui --explore --width 1280 --height 720
scripts/earthforge-ui --maplibre
```

The osgEarth viewer (except explicit earth scenes) and installed MapLibre
launcher resolve the first available asset directory in this order.

1. `--asset-root DIR`
2. `EARTHFORGE_ASSET_ROOT`
3. `$XDG_DATA_HOME/earthforge` (defaults to `$HOME/.local/share/earthforge` when unset or relative)
4. `$HOME/.local/share/openroadcode`

An explicit invalid directory fails immediately. Directory selection does
not merge layouts or search other roots for missing files. Relative overrides
use the invoking directory. Paths and sources appear on stderr. Review
logs for private paths before sharing. With no root, osgEarth can still
use a standalone archive or the plain globe. Existing imagery catalogs,
terrain and map packs stay in place.

MapLibre needs a complete compatible pack. Its launcher accepts `--map-pack`
or `EARTHFORGE_MAP_PACK` for a dedicated pack. Explicit CLI paths take
precedence. The bare MapLibre binary accepts an explicit root or pack and
keeps its built-in style without either. Pass `--installed-map-pack` to
enable implicit directory discovery. The legacy `scripts/viewer-termux.sh`
and `scripts/run-termux.sh` both delegate to the managed MapLibre launcher.
Set `EARTHFORGE_SCENARIO` to override the Detroit recording. Explicit
`--scenario`, `--explore` or `--relative-scenario` takes precedence.
For unattended sessions set `EARTHFORGE_FOREGROUND_X11=0`.

With `--auto-location`, supply both coordinates to bypass acquisition.
Otherwise a qualified device fix is required. Missing or out-of-range fixes
stop launch. Automatic location selects relative playback unless a recording
or another playback mode has been selected.

For native roads, `--road-archive FILE` precedes `EARTHFORGE_ROAD_ARCHIVE`,
then `maps/vector/openroadcode.mbtiles` under the selected root. An override
does not relocate imagery. An explicit `--map-pack` selects regional mode.
Direct standalone launches still require dataset, revision and credit.
Use `bash scripts/validate_osgearth_roads.sh` for the Detroit survey and
interactive launch with the OpenRoadCode defaults. It accepts the root,
archive and size flags above and computes the SHA-256 revision. Set
`EARTHFORGE_ROAD_DATASET` and `EARTHFORGE_ROAD_CREDIT` for other provenance.

`--width` and `--height` independently override `EARTHFORGE_WIDTH` and
`EARTHFORGE_HEIGHT` in pixels. Defaults are 1280 by 720. For the historical
Termux comparison set 1050 and 2100. Only Termux receives X11 foreground
requests after readiness. Set `EARTHFORGE_FOREGROUND_X11=0` to disable them.
Linux uses the existing desktop environment. Exit or Ctrl+C closes the
viewer and the launcher waits for it to stop.

## Native Termux (experimental)

Use an existing Termux:X11 session and installed Clang, CMake, Ninja, SDL2, Mesa and pkg-config development libraries. No packages are installed automatically. The SDK uses a separate Android ABI identity and persistent workspace; the existing MapLibre checkout supplies Git objects only. The pinned thread-name patch is applied to the managed checkout.

```sh
scripts/earthforge-sdk --maplibre
cmake --preset viewer-termux
cmake --build --preset viewer-termux --parallel "$(nproc)"
DISPLAY=:1 EGL_PLATFORM=surfaceless ./build/viewer-termux/earthforge-viewer --backend maplibre
```

Use --software for fallback. Native Termux is not yet runtime-qualified. Linux SDK recipe identities change when shared SDK integration files change.

Regional schema-2 deployments may omit the national-freeways source and database. If the style declares that source, its database remains required. The primary openroad vector database is always required.

Set `EARTHFORGE_PROFILE=1` for MapLibre GL identity from its own backend context and per-frame wall-clock preparation, combined render/readback and presentation timings. Use a bounded `--frames` run; profiling output itself adds overhead. The combined render interval includes resource loading and still-image synchronization, not just GPU execution.

MapLibre retains the loaded style while overlay coordinates or vehicle heading change. Group reordering and boundary geometry changes can reload the style. Inventory changes and semantic paint edits reuse it. The profiling reload field distinguishes these paths. On qualified Termux hardware, launch with `MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink EGL_PLATFORM=surfaceless SDL_VIDEODRIVER=x11 DISPLAY=:1` and unset `LIBGL_ALWAYS_SOFTWARE`; use 1050x590 for the tested phone viewport.

The persistent renderer now compares owned SI geometry and overlay descriptors before constructing style JSON. Static boundaries are compared exactly (not by borrowed pointer); only changed overlay coordinates are serialized on warm frames. Structural changes still rebuild the style. For repeatable Android launches, use `bash scripts/viewer-termux.sh` with optional viewer arguments such as `--frames 30`. The launcher uses the qualified Zink configuration and display-fitted viewport; it does not install drivers or modify system settings.

On Termux, the launcher starts the viewer and brings the existing Termux:X11 activity to the foreground, following OpenRoadCode's `runOrcUi` pattern. Set `EARTHFORGE_FOREGROUND_X11=0` for unattended profiling or remote launches. A failed Android activity launch is nonfatal; open Termux:X11 manually. The X11 server must already be running.

The Termux launcher now defaults to `--fit-display --width 1280 --height 720`. SDL usable display bounds are queried at startup, with a 30-pixel decoration allowance per dimension; the requested aspect ratio is preserved to integer-pixel rounding, without upscaling. Use `--fixed-size --width 1050 --height 590` for identical-resolution benchmarks. Desktop launches retain fixed 1280x720 unless fitting is requested. This is startup fitting, not live rotation or resizing.

Semantic overlay sources persist even when empty. Each route, POI, aircraft and vehicle group has line, circle and symbol sources; data-driven properties retain per-feature color, size, opacity and heading. Within a semantic group, lines draw below circles and symbols (aircraft trails below all aircraft markers); same-type feature order is retained. Changes in inventory update only affected collections. Boundary geometry and changes to visible semantic group order still require style reload. The default group order matches LayerLayout.

Aggregate benchmark: `EARTHFORGE_PROFILE_SUMMARY=1 bash scripts/viewer-termux.sh --benchmark --seconds 30 --stress-entities 100`. The synthetic inventory cycles empty, half and full every 60 frames, with moving markers and selection changes, but no synthetic trails. Omit stress for recorded playback. Benchmark excludes first frame from warm processing and interval percentiles, reports completed host presentation calls (not physical scanout), process CPU relative to one core and Linux peak RSS. Use fixed resolution for comparisons. Duration is bounded to 300 seconds; frame-only benchmarks to 18000 frames. Per-frame profiling remains optional.

MapLibre summary additionally reports warm preparation, render/readback and presentation mean/P50/P95/P99/max, source updates/skips and uploaded feature counts. Percentiles retain the first 18000 warm samples; mean and maximum cover all warm frames. Dynamic collections are built directly with native Mapbox geometry and feature values; initial style and boundary JSON remain unchanged. Primitives are grouped in one pass, with exact owned-value comparisons before source publication. No telemetry cadence or workload changes are introduced.

The summary now splits render/readback into still-render completion wait and framebuffer readback. Render wait includes resource and run-loop work, not just GPU execution; readback can include GPU synchronization. The combined metric includes context activation/deactivation and callback completion overhead. This diagnostic retains the pinned headless frontend's still-render lifecycle and existing SDL surface presentation. Direct GPU window presentation remains a separate integration step.

Experimental direct presentation: pass `--gpu-window` to the MapLibre viewer. The SDL host owns an ES 3 context and swaps through the MapLibre renderable resource; the shared scene/style pipeline does not read CPU pixels in this mode. Default remains the validated headless surface path. Window initialization failures are explicit; rerun without the flag for fallback. Render wait includes window swap work; readback samples are omitted. This path requires runtime qualification on each host.

Touch input: `--input-debug` logs delivered SDL pointer/gesture event types; explicit finger tracking uses pixel-space distance ratios for pinch zoom, without double-applying SDL multigesture events. X11 mouse emulation may not deliver finger events. `--touch-controls` opens an optional separate four-button SDL panel (+, -, F follow, N north); keyboard N resets north, keypad +/- also zoom. The panel is opt-in and should be disabled for performance comparisons. GPU summaries report cumulative swap time per submitted warm frame and total swap count; swap is included in the render stage, not additive. The panel and gesture behavior require host validation.

The separate control panel is superseded by in-window MapLibre controls (`--touch-controls`) in both presentation modes. GPU controls use scissored color clears before swap, restoring touched GL state; headless controls use SDL surface fills. Hit testing shares the same rectangles. The GPU window requests zero alpha bits and forces framebuffer alpha opaque before swap while preserving RGB, to investigate X11 compositing haze. Actual alpha bits are logged. This is a targeted hypothesis, not confirmed visual parity. Swap timing now includes host overlay/opacity work. Globe controls are not yet supported.

North resets bearing and suspends tracking (manual mode); Follow resumes vehicle tracking. Mouse-wheel zoom uses fractional deltas and honors flipped direction; SDL multigesture is a fallback only when two explicit fingers are not tracked. `--linear-window` is a GPU-only diagnostic disabling automatic sRGB writes on context activation when GL_EXT_sRGB_write_control is available. The default path is unchanged; compare screenshots at identical camera settings. Window color encoding is logged (0x2601 linear, 0x8c40 sRGB; zero means query did not provide a value). No claim of visual parity is made.

Two-finger motion now applies centroid pan, distance-ratio zoom and signed angle rotation (shortest angular difference). `--pixel-probe` reports first-frame mean RGBA and sixteen matching pixel coordinates before host controls/opacity/presentation, using a single diagnostic GPU readback. Use identical fixed viewport and scenario, without controls; first-frame resource readiness may differ, so pixel differences are diagnostic rather than an automated parity assertion. Normal GPU mode retains zero readback.

Direct GPU windows now disable automatic sRGB framebuffer writes when GL_EXT_sRGB_write_control is advertised, both on context activation and default framebuffer binding. This preserves the existing headless numeric color convention. Pixel probes sample frames 1, 60 and 120 to detect delayed state changes. Hosts without the extension retain previous behavior; visual qualification remains necessary.

International non-emphasized boundaries interpolate width and opacity at zoom 0/4/7/10 (0.6/0.8/1.0/1.2 px, 0.35/0.45/0.55/0.65 opacity). Emphasized and other boundary types retain their original styling. Startup logs separate pack, scene, window, renderer/camera and first presentation timing; the title shows warming until 30 consecutive frames meet the processing deadline. This is a timing heuristic, not tile/glyph readiness or a gate on input or telemetry. No artificial delay is introduced; benchmarks retain their original inclusion rules.

Recorded viewer playback uses monotonic elapsed time, with configurable --vehicle-hz (20), --aircraft-hz (5), --trail-hz (2), each 1–60. Recorded poses interpolate between sampled endpoints (shortest longitude/heading path); loop boundaries reset trail and never interpolate across the recording seam. Trail history is bounded to 256 samples and updates independently. Synthetic stress inventory remains generated at render cadence using elapsed-time phase, not aircraft sample cadence, to preserve a demanding workload. Counters report observed sample slots, not actual live telemetry messages; skipped slots are not replayed. This is recorded playback only, not a live prediction policy.

## Generic playback and live styling

The two sample tracks use registered pointer icons. V follows Lead and A
tracks Relay. Set independent `--lead-hz`, `--relay-hz` and `--trail-hz`
rates from 1 to 60. Existing vehicle and aircraft flags remain aliases.
The optional `--theme-editor` uses Tab to cycle features. R, G and B increase
each channel by eight. Hold Shift to decrease. The title shows the selected
feature, edit color and unavailable capabilities. Backspace restores a group.
Keys 1 through 5 select TechForge, Night, Daylight, Tactical and Minimal.
The editor leaves pointer and multitouch routing unchanged.

Use `--stress-entities 5000` for up to 5,000 synthetic tracks alongside Lead.
The older `--stress-aircraft` spelling remains available. Relay and flight
modes are unavailable in stress playback. The standalone native grid benchmark
accepts an optional third positional argument after GPU and driver for a
fixed 0 to 5,000 tracks. Its MapLibre readback measurements are separate
from the viewer GPU window. See [qualification commands](entities-and-styling.md#maintainer-qualification).

## Shared road and building geometry

With `EARTHFORGE_ENABLE_VECTOR_PACK=ON`, pass `--shared-geography` and
`--map-pack` to use the [retained feature stream](shared-geography.md)
on any backend. The original pack and the default viewer path remain available.
