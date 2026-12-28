# Native road performance audit

## Evidence

The maintainer reports about 60 FPS before roads and 3–15 FPS with roads on
Termux at 1050×2100. Toggling layers isolated roads. In Detroit tile
14/4412/6061, paths and service roads account for 2,936 of 3,748 eligible
features (78%). This is one source tile, not a count of visible drawables.
The maintainer measured these EF-R02d results before the paging changes.

| Case | FPS | Peak RSS (MiB) |
| --- | ---: | ---: |
| Off | 51.24 | 181 |
| Major | 34.70 | 914 |
| All | 14.12 | 1653 |
| 1024 | 20.61 | 1937 |
| Cascade | 11.87 | 2129 |

The cascade sample ended with 1,151 requests, 1,019 live payloads, 132 empty
results and zero destroyed payloads. It counted 140,814 selected features,
373,495 line references and 1,728,510 logical vertices. Sampled cull, CPU
draw and GPU timings were 38.64, 116.66 and 19.96 ms. These samples can
overlap and cover different intervals. They suggest CPU submission or driver
waiting deserves investigation. They do not establish the bottleneck.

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
- **Paging.** The EF-R02d camera-distance default refines when distance to
  the near side of the page sphere is at most six radii. At one 512-pixel
  source tile per map zoom, a near-nadir view can therefore request a wide
  neighborhood if frustum tests are disabled. SimplePager creates four
  siblings together and will subdivide empty parents for sparse datasets.
- **Visibility.** CullingUtils.cpp ToggleVisibleCullCallback traverses hidden
  layers in an empty bin. PagedNode2 can still start loads and refresh page
  lifetimes. This corrects the earlier assumption that hiding stops paging.
- **Optimization controls.** GeometryCompiler defaults include state sharing,
  geometry merging and vertex ordering. Their effect varies by geometry path.
  SimplifyFilter supports topology preservation through GEOS when built in.
  Resampling and explicit tessellation can add vertices. Neither is a
  substitute for reducing the number of short independent strips.

## EF-R02e paging corrections

- DrapeableNode disables culling by default. OSG Node.cpp propagates that
  state up the graph and Node::isCullingActive checks the descendant count.
  This bypasses normal CullVisitor sphere rejection for affected branches.
  EarthForge restores culling on bounded road tile wrappers. DrapingCullSet
  accepts their **children** in the overlay pass. This path does not walk
  back up through SimplePager, so extra drape cameras alone do not explain
  the request count.
- The layer now uses native SCREEN_SPACE refinement. CullingUtils::getPixelSize
  estimates projected sphere diameter using near-side depth. PagedNode2
  divides by LOD scale and compares against 1,024 pixels plus native screen
  error. At nadir a nominal tile has a diagonal near 724 pixels and its
  parent near 1,448 before perspective adjustment. This initial threshold
  is a tuning choice. Check high pitch, viewport edges and displaced terrain
  for clipping. SimplePager masks disjoint descendant pages before traversal.
  Intersecting sparse pages can still refine. All classes remain available
  through archive LOD 14 and the finest payload remains available on overzoom.
- REFINE_REPLACE was already the default and is now explicit. PagedNode2
  traverses the static parent until the child group merges, then traverses
  that group instead. Parent storage persists for fallback. Source retries
  for empty keys can still use coarser geometry. There is no evidence that
  both complete levels draw simultaneously in the same view.
- PagingManager flushes untouched entries within its per-frame budget when
  the object releaser is available. The pin comments out
  KEEP_NODES_THAT_ARE_CULLED_BUT_IN_RANGE. Auto-unload defaults on with a
  zero-second timeout. In-range visited nodes are touched every frame.
  Unload advances a revision to invalidate stale completions. SimplePager
  checks cancellation between siblings and rejects partial replacements.
  SQLite and MVT decode are not preemptible mid-read. TiledModelLayer also
  keeps a 32-entry local cache. Zero retirements in a stationary view are
  consistent with continued touches and retained references. Only final
  wrapper destruction increments retired. This cannot diagnose a leak alone.
- Hiding now masks the road root and showing restores its prior mask. Pending
  work may drain. The geographic gate, projected-size threshold, native
  expiration and archive maximum bound refinement, without a hard RSS or
  tile-count guarantee. No global terrain or imagery pager settings changed.

## Reproduction and interpretation

Run `EARTHFORGE_ROAD_AUDIT=1 bash scripts/validate_osgearth_roads.sh` on a
running Termux:X11 display. Keep the camera stationary for all four fresh
processes. The launcher foregrounds X11 on first presentation. The default
duration is 25 seconds per case, adjustable with EARTHFORGE_CASE_SECONDS.
Keep the archive, imagery root, GPU driver, resolution and power mode fixed.
Repeat in reverse order manually if heat affects later trials.

| Case | EARTHFORGE_ROADS | EARTHFORGE_ROAD_BATCH |
| --- | --- | --- |
| off | off | 0 |
| major | major | 0 |
| unbatched | all | 0 |
| batched | all | 1 |

All cases use default draping. The script clears cascade and texture size
overrides. The major baseline keeps motorway through tertiary.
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
  bytes cover position arrays only. EF-R02d counted graph occurrences.
  EF-R02e reports those as live_line_refs and deduplicates pointer identities
  within each payload for live_line_drawables and position estimates. These
  totals do not deduplicate across separate payloads. road_lod lists each
  level as requests/live/retired. Requests exclude L2 hits. Compare a pan
  away and back as well as stationary viewing. Compare with benchmark process peak RSS.
  Compare late samples separately from startup and note any interrupted run.
  Repeat without counters to assess instrumentation cost.

## EF-R02f native batching

The maintainer measured EF-R02e at 59.10 FPS off, 58.50 major, 24.85 all,
24.56 with smaller draping and 19.64 cascade. Full roads converged at 145
requests, 100 live tiles, 32,614 selected features and 94,377 line drawables.
A smaller overlay reduced GPU time without improving FPS. This motivates
testing fewer submissions at the same detail level.

Batching defaults on. Set `EARTHFORGE_ROAD_BATCH=0` for the original path.
World-width polygonization would change stroke scaling and native GL lines
would retain one wrapper per strip. Instead, the tile worker traverses each
LineGroup before draping and merges compatible adjacent GPU strips using
OSG MergeGeometryVisitor. The pinned LineDrawable exposes compiled Geometry
through NodeVisitor traversal. The worker copies the first wrapper and merges
expanded arrays and rebased triangle sets into that private copy. It keeps
the native shader, color, endpoint neighbors, width and provoking vertex order.
Every source contributes a multiple of four slots so the shader's vertex ID
modulo four is unchanged. No index connects separate strips. Batches split
before exceeding 65,532 expanded vertices. Unsupported layouts, callbacks,
named lines, partial draws and state boundaries retain separate drawables.
This relies on the pinned layout. Recheck the fixture on SDK changes.

Compare the last stable `road_batch` lines for both full modes. These count
live LineGroup child occurrences and primitive sets before and after merging.
They exclude other scene content. The unbatched counts should match pairwise.
For batched roads look for lower output counts with unchanged selected feature
and vertex totals, live logical vertices and LOD distribution. Compare frame
percentiles, compilation time and peak RSS. Inspect disconnected streets,
sharp bends, width transitions, draping and overzoom at matching camera poses.
Hardware performance and visual equivalence require maintainer validation.

## Viewer pixel widths

EF-R02f on Termux measured 58.65 FPS batched, 25.37 unbatched and 58.92
disabled. Batching reduced 94,377 drawables to 297. These are pre-EF-R02g
measurements.

The pinned LineDrawable.glsl expands in the active camera's pixel grid,
rounding the width down and accounting for smoothing and device scale.
DrapingTechnique uses a separate camera with an optimized projection.
A texture pixel can therefore span several display pixels. The observed
motorway magnification is consistent with that mechanism. Its magnitude
has not been measured.

EF-R02g targets **full stroke diameter in framebuffer pixels** perpendicular
to a straight segment. Shared road paint uses integer viewer zoom, including
6.5 px for freeways at 14 and 10 px at 18. No additional latitude, DPI or
texture-size multiplier applies. Source LOD still controls eligibility.
Class bins draw paths, service, residential, secondary, primary and freeway
in that order, regardless of the relative widths at a particular zoom.
Independent strips retain native flat endpoints and limited miters. There
is no junction polygon, new connection or inferred grade separation.

Two road-only VirtualProgram functions bracket the pinned GPU line clip
function. The main cull supplies the actual view, projection and viewport.
The drape cull cancels the world translation in double precision before
upload. Native adjacency and bend handling operate in viewer pixel space.
The final offset is normalized for native width quantization and mapped
back onto the local drape-view XY plane. This assumes the viewer's single
main view and standard draping camera. Steep relief, grazing angles,
texture sampling and subtexel strokes can change apparent coverage.
Cascade draping and other SDK revisions need separate visual qualification.

Run `bash scripts/validate_osgearth_roads.sh` for interactive validation.
Measure an isolated straight carriageway away from merges at zoom 14,
then 16 and 18. Repeat after rotating and tilting, at another latitude
within coverage and with a second viewport size. Inspect bends, tile seams,
intersections and parallel carriageways. Compare the same poses with
`EARTHFORGE_ROAD_BATCH=0`. Both modes use the same width correction.
The offline fixture checks projection inputs, zoom widths and render state.
It cannot check shader linkage, sampling or measured screen coverage.
