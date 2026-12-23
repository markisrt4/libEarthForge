# Installed renderer lifecycle

Link the installed EarthForge::MapLibre or EarthForge::OsgEarth component.
Use native.hpp for construction and RendererIf for subsequent operations.
Backend selection is a host policy; no upstream types are needed.

Construct, configure, render and destroy on the same owning thread.
MapLibre's image callback borrows RGBA8 pixels only for the duration of
the callback. Copy them if retention is required. Credit callbacks must
likewise copy text before returning. Host callback resources must outlive
the renderer. For embedded rendering, the host owns the graphics context
and must keep it valid through renderer destruction.

Query capabilities and camera limits before requesting optional features.
Camera coordinates and angles are radians; viewport dimensions are physical
pixels. A false render result indicates unsupported submission, not success.
Static geography is retained by shared immutable ownership; per-frame
overlays are borrowed only during submission. Destroy the renderer before
destroying the host window or context.

The external consumer exercises two camera poses and frame submissions
using only installed headers and libraries. MapLibre additionally checks
RGBA output size. This is an offline lifecycle smoke test, not geographic
asset fidelity, embedded-window or performance qualification.
