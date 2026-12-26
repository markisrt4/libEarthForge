# EF-R02d native road performance audit

## Evidence

The maintainer reports about 60 FPS before roads and 3–15 FPS with roads on
Termux at 1050×2100. Toggling layers isolated roads. In Detroit tile
14/4412/6061, paths and service roads account for 2,936 of 3,748 eligible
features (78%). This is one source tile, not a count of visible drawables.
No new hardware measurements accompany this audit.

## Confirmed source behavior

Source references below use the dependencies.env pins for osgEarth
161f3b30 and OpenSceneGraph 3.6.5 a827840b.

- **Compilation.** RoadSource selects transportation lines. FeatureStyleSorter
  groups by style and can retry a parent on empty results. TiledFeatureModelLayer
  crops each bucket and invokes GeometryCompiler. BuildGeometryFilter takes
  the pixel-width path and creates LineDrawable strips per line part. The
  LineGroup optimizer shares state and invokes MergeGeometryVisitor. In
  osgUtil/Optimizer.cpp that visitor checks child asGeometry(). LineDrawable
  derives from Drawable with a private Geometry and does not override
  asGeometry(). Consequently this merge cannot combine those wrappers.
  osgUtil/RenderBin defaults to state sorting. Sorting can reduce state
  changes while leaving many separate submissions.
- **Width and expansion.** Shared freeway paint reaches 6.5 pixels at source
  LOD 14. LineSymbol has no explicit tessellation here. Stroke defaults to
  flat caps and round joins, but BuildGeometryFilter's pixel path passes
  width to LineDrawable, bypassing the world-width polygon stroke builder.
  GPU line strips expand each point to four current/previous/next positions
  and emit six triangle indices per segment. Native GL lines are an upstream
  alternative with driver-dependent width limits.
- **Draping.** Each payload has a DrapeableNode. Cull submits these to a
  shared draping manager. MapNode normally selects DrapingTechnique with a
  pre-render camera and an RGBA8 overlay sampled by the terrain. This is
  shared work per view, not a texture per road tile. Without an override
  the technique initializes the side to min(2048, maximum fast texture size).
  A 2048 square color target costs 16 MiB, a 1024 target 4 MiB, before other
  attachments or mipmaps. CascadeDrapingDecorator uses texture-array layers
  and multiple pre-render cameras. Availability and cost depend on the driver.
- **Paging.** TiledModelLayer defaults to camera distance with range factor
  6 and replacement refinement. SimplePager uses tile radius times the
  factor. Camera zoom and tile LOD can differ. The profile caps this archive
  at 14. Closer views reuse the finest payload and its paint. SimplePager
  checks cancellation around child creation and EarthForge checks between
  features. The pinned MVT.cpp SQLite step and readTile do not poll progress.
  PagedNode2 supports automatic unloading, but in-range pages can remain.
- **Visibility.** VisibleLayer defaults to a cull callback when hidden.
  That blocks normal rendering and new cull-driven refinement under the
  layer. It does not close the source, flush pages or synchronously cancel
  pending work. For a clean baseline use off, which never attaches the layer.
- **Optimization controls.** GeometryCompiler defaults include state sharing,
  geometry merging and vertex ordering. Their effect varies by geometry path.
  SimplifyFilter supports topology preservation through GEOS when built in.
  Resampling and explicit tessellation can add vertices. Neither is a
  substitute for reducing the number of short independent strips.

## Reproduction and interpretation

Run `EARTHFORGE_ROAD_AUDIT=1 bash scripts/validate_osgearth_roads.sh` on a
running Termux:X11 display. Keep the camera stationary for all five fresh
processes. The launcher foregrounds X11 on first presentation. The default
duration is 25 seconds per case, adjustable with EARTHFORGE_CASE_SECONDS.
Keep the archive, imagery root, GPU driver, resolution and power mode fixed.
Repeat in reverse order manually if heat affects later trials.

| Case | EARTHFORGE_ROADS | osgEarth setting |
| --- | --- | --- |
| off | off | No road model |
| major | major | Default drape, motorway through tertiary |
| all | all | Default drape, all eligible classes |
| small | all | OSGEARTH_OVERLAY_TEXTURE_SIZE=1024 |
| cascade | all | OSGEARTH_USE_CASCADE_DRAPING=1 |

Unset both osgEarth variables for default draping. Even a value of 0 for
the cascade variable enables it. Major mode filters after native decoding.
For an interactive visibility check run the ordinary validation script with
EARTHFORGE_ROAD_STATS=1. Hide roads, pan beyond the previous view and wait
for active work to drain. Compare request deltas while hidden and after
restoring the layer. Check visual quality and motorway widths at equal zoom.

- EARTHFORGE_ROAD_STATS=1 enables OSG update, cull, CPU draw and asynchronous
  GPU timings averaged over available Stats ring samples. GPU can be delayed
  or unavailable. About every two seconds one frame also collects camera
  scene counts. These are scene-wide and may omit nested passes. Primitive
  sets and drawables are submission indicators. Exact GL draw calls and
  per-pass GPU times are unavailable from these counters.
- Road totals count in-coverage tile callbacks, active builds, outcomes,
  highest requested LOD, native source reads and features from completed
  cursors. Tile latency includes source work, clipping and compilation,
  excluding queue wait and display. Parent retries and cache hits can make
  reads and requests differ. Counts are cumulative and concurrent.
- Live tiles count retained drape wrappers including pending and retiring
  payloads. Live line counts come from one walk at compilation. Estimated
  bytes cover position arrays only. Compare with benchmark process peak RSS.
  Compare late samples separately from startup and note any interrupted run.
  Repeat without counters to assess instrumentation cost.

## Hypotheses and priorities

1. **EF-R02e** If major reduces steady cull/draw time and drawable counts,
   first gate paths and service roads by view scale or explicit detail policy.
   A higher source LOD threshold alone would hide them permanently at max 14.
   Test narrower freeway paint separately. Drape texture pixels can project
   wider than screen pixels. Compare the same location across drape modes.
2. **EF-R02e** If GPU time follows overlay resolution, tune native draping
   against sharpness and stability. If it follows line vertices, compare
   native simplified geometry and GL lines with the default GPU strips.
3. **EF-R02f** If requests and build latency dominate during motion, compare
   native range factors and screen-space LOD before changing residency.
   If steady draw submission dominates, qualify upstream batching options
   for pixel lines before changing the rendering path.
