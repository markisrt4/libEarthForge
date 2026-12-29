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

reports = _native.Entities()
report = _native.Entity()
report.id = "vehicle"
report.position = _native.GeographicPoint(0.0, 0.0)
report.timestamp_s = 1.0
reports.update([report])
report.position = _native.GeographicPoint(0.1, 0.0)
report.timestamp_s = 2.0
reports.update([report])
reports.sample(1.5)
assert abs(reports.display("vehicle").position.longitude_rad - 0.05) < 1e-8
assert reports.latest("vehicle").timestamp_s == 2.0
assert reports.remove("vehicle")
assert not reports.remove("vehicle")

gesture = _native.GestureRecognizer()
phase = _native.PointerPhase
for index in range(3):
    gesture.update(_native.PointerEvent(index, phase.DOWN, index * 10.0, 0.0))
delta = gesture.update(_native.PointerEvent(0, phase.MOVE, 0.0, -30.0))
assert abs(delta.pitch - 0.08726646259971647) < 1e-12
assert delta.right == delta.up == delta.zoom == delta.rotation == 0
gesture.reset()
assert gesture.contact_count() == 0
pointer = _native.PointerInput()
pointer.press(0.0, 0.0)
assert pointer.move(2.0, 3.0, lambda right, up: right == -2 and up == 3)
assert pointer.release(2.0, 3.0, 1.0, False) == _native.PointerRelease.IGNORED
pointer.press(0.0, 0.0)
assert pointer.release(0.0, 0.0, 2.0, False) == _native.PointerRelease.CLICK
pointer.press(0.0, 0.0)
assert pointer.release(0.0, 0.0, 2.2, False) == _native.PointerRelease.ZOOM_IN
assert _native.wheel_zoom(1) > 0
pointer.reset()
