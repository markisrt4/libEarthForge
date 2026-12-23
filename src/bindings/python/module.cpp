#include "earthforge/input/gesture_recognizer.hpp"
#include "earthforge/input/pointer_input.hpp"
#include "earthforge/interfaces/camera_types.hpp"
#include "earthforge/interfaces/renderer_types.hpp"
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#ifdef EARTHFORGE_PY_XINPUT2
#include "earthforge/input/xinput2_touch_source.hpp"
#endif
#include "entities.hpp"
#include "renderer_bridge.hpp"

namespace py = pybind11;
using namespace earthforge;

PYBIND11_MODULE(_native, module) {
    py::class_<GeographicPoint>(module, "GeographicPoint")
        .def(py::init<double, double>(), py::arg("longitude_rad"), py::arg("latitude_rad"))
        .def_readwrite("longitude_rad", &GeographicPoint::longitude_rad)
        .def_readwrite("latitude_rad", &GeographicPoint::latitude_rad);
    py::class_<MapCamera>(module, "MapCamera")
        .def(py::init<GeographicPoint, double, double, double>(), py::arg("center"),
             py::arg("zoom_level"), py::arg("bearing_rad"), py::arg("pitch_rad"))
        .def_readwrite("center", &MapCamera::center)
        .def_readwrite("zoom_level", &MapCamera::zoom_level)
        .def_readwrite("bearing_rad", &MapCamera::bearing_rad)
        .def_readwrite("pitch_rad", &MapCamera::pitch_rad);
    py::class_<Viewport>(module, "Viewport")
        .def(py::init<std::uint32_t, std::uint32_t>(), py::arg("width_px"), py::arg("height_px"))
        .def_readwrite("width_px", &Viewport::width_px)
        .def_readwrite("height_px", &Viewport::height_px);
    py::enum_<PointerPhase>(module, "PointerPhase")
        .value("DOWN", PointerPhase::down)
        .value("MOVE", PointerPhase::move)
        .value("UP", PointerPhase::up)
        .value("CANCEL", PointerPhase::cancel);
    py::class_<PointerEvent>(module, "PointerEvent")
        .def(py::init<std::int64_t, PointerPhase, double, double>(), py::arg("id"),
             py::arg("phase"), py::arg("x"), py::arg("y"))
        .def_readonly("id", &PointerEvent::id)
        .def_readonly("phase", &PointerEvent::phase)
        .def_readonly("x", &PointerEvent::x)
        .def_readonly("y", &PointerEvent::y);
#ifdef EARTHFORGE_PY_XINPUT2
    module.attr("xinput2_available") = true;
    py::class_<XInput2TouchSource>(module, "XInput2TouchSource")
        .def(py::init<unsigned long>(), py::arg("window"))
        .def("poll", &XInput2TouchSource::poll);
#else
    module.attr("xinput2_available") = false;
#endif
    py::class_<GestureDelta>(module, "GestureDelta")
        .def_readonly("right", &GestureDelta::right)
        .def_readonly("up", &GestureDelta::up)
        .def_readonly("zoom", &GestureDelta::zoom)
        .def_readonly("rotation", &GestureDelta::rotation)
        .def_readonly("pitch", &GestureDelta::pitch);
    py::class_<GestureRecognizer>(module, "GestureRecognizer")
        .def(py::init<>())
        .def("update", &GestureRecognizer::update)
        .def("reset", &GestureRecognizer::reset)
        .def("contact_count", &GestureRecognizer::contact_count);
    py::enum_<PointerInput::Release>(module, "PointerRelease")
        .value("IGNORED", PointerInput::Release::ignored)
        .value("CLICK", PointerInput::Release::click)
        .value("ZOOM_IN", PointerInput::Release::zoom_in)
        .value("ZOOM_OUT", PointerInput::Release::zoom_out);
    py::class_<PointerInput>(module, "PointerInput")
        .def(py::init<>())
        .def("press", &PointerInput::press)
        .def("move",
             [](PointerInput& input, double x, double y, py::function pan) {
                 return input.move(
                     x, y, [&](double right, double up) { return pan(right, up).cast<bool>(); });
             })
        .def("release", &PointerInput::release)
        .def("reset", [](PointerInput& input) { input = {}; });
    module.def("wheel_zoom", &wheel_zoom);
    bind_entities(module);
    bind_renderer(module);
    module.def("valid_point", &valid_point);
    module.def("ground_metres_per_pixel", &ground_metres_per_pixel);
}
