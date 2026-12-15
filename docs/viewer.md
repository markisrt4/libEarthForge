# Standalone native viewer

Use Ubuntu 24.04 with Python 3.12+, CMake 3.25+, a display server and SDL2.
Start in the repository root after the [branch synchronization steps](validation.md).
The viewer needs neither Chromium nor an OpenRoadCode checkout.

## Start with one backend

```bash
scripts/setup_native.sh --maplibre &&
cmake --preset viewer-maplibre &&
cmake --build --preset viewer-maplibre --parallel 2 &&
build/viewer-maplibre/earthforge-viewer --backend maplibre
```

Substitute osgearth or cesium throughout for an individual globe build. For one
executable containing all three engines, provision and configure once.

```bash
scripts/setup_native.sh --all &&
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

## Provisioning and reuse

- The coordinator runs setup_host.sh with the selected profiles, setup_venv.sh
  and install_maplibre.sh, install_osgearth.sh or install_cesium.sh. Combine
  selectors. Use --skip-host or --skip-venv only for a prepared host. Install
  quality tooling separately with scripts/install_forge_ci.sh.
- Set EARTHFORGE_SDK_ROOT to an absolute path before setup and configuration
  to relocate .sdk. Set BUILD_JOBS to limit SDK concurrency (default 2).
  Use EARTHFORGE_VENV for the navigation environment. Only apt needs elevation.
- Source checkouts and build trees are revision-specific. Repeating setup
  reuses incremental builds. Each installer links a consumer without running
  it before publishing a paths file. After changing compiler, SDK root or
  triplet use a fresh CMake build tree. Cesium uses its upstream vcpkg pin and
  needs substantial time and disk space for a first installation.
- The MapLibre installer first inspects MAPLIBRE_SRC (default /src/maplibre-native)
  and MAPLIBRE_BUILD (default build-linux-opengl under that tree, also accepts
  ORC's BUILD_DIR). It checks the Git revision, source state, CMake options,
  archives, headless object and linkage. A mismatch selects a separate pinned
  build. It never configures or rebuilds the external tree. Keep the original
  tree available when it is reused. A link check cannot establish GPU support.
- To check a provisioned native target locally, set EARTHFORGE_CI_NATIVE to
  maplibre, osgearth or cesium before the [Forge CI commands](validation.md).
  Unset it before other builds.
