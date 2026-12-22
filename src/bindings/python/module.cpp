#include "earthforge/interfaces/camera_types.hpp"
#include "earthforge/interfaces/renderer_types.hpp"
#include <pybind11/pybind11.h>
#include "renderer_bridge.hpp"
#include "entities.hpp"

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
    bind_entities(module);
    bind_renderer(module);
    module.def("valid_point", &valid_point);
    module.def("ground_metres_per_pixel", &ground_metres_per_pixel);
}
