"""Exercise native bindings without a graphics SDK."""
import sys

sys.path.insert(0, sys.argv[1])
import _native

point = _native.GeographicPoint(0.0, 0.0)
assert _native.valid_point(point)
assert not _native.valid_point(_native.GeographicPoint(0.0, 2.0))
view = _native.MapCamera(point, 8.0, 0.0, 0.0)
scale = _native.ground_metres_per_pixel(view)
view.zoom_level = 9.0
assert scale > 0
assert abs(_native.ground_metres_per_pixel(view) * 2 - scale) < 1e-8
assert _native.Viewport(640, 360).width_px == 640
