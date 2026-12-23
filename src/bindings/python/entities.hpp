#pragma once
#include "earthforge/scene/entities.hpp"
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

inline void bind_entities(pybind11::module_& module) {
    namespace py = pybind11;
    using namespace earthforge;
    py::enum_<AltitudeReference>(module, "AltitudeReference")
        .value("ELLIPSOID", AltitudeReference::ellipsoid)
        .value("MEAN_SEA_LEVEL", AltitudeReference::mean_sea_level)
        .value("PRESSURE", AltitudeReference::pressure)
        .value("UNKNOWN", AltitudeReference::unknown);
    py::class_<EntityAltitude>(module, "EntityAltitude")
        .def(py::init<double, AltitudeReference>(), py::arg("altitude_m"), py::arg("reference"))
        .def_readwrite("altitude_m", &EntityAltitude::altitude_m)
        .def_readwrite("reference", &EntityAltitude::reference);
    py::class_<Entity>(module, "Entity")
        .def(py::init<>())
        .def_readwrite("id", &Entity::id)
        .def_readwrite("icon", &Entity::icon)
        .def_readwrite("label", &Entity::label)
        .def_readwrite("position", &Entity::position)
        .def_readwrite("altitude", &Entity::altitude)
        .def_readwrite("heading_rad", &Entity::heading_rad)
        .def_readwrite("pitch_rad", &Entity::pitch_rad)
        .def_readwrite("roll_rad", &Entity::roll_rad)
        .def_readwrite("timestamp_s", &Entity::timestamp_s)
        .def_readwrite("update_hz", &Entity::update_hz)
        .def_readwrite("layer", &Entity::layer)
        .def_readwrite("visible", &Entity::visible)
        .def_readwrite("history_limit", &Entity::history_limit);
    py::class_<Entities>(module, "Entities")
        .def(py::init<>())
        .def("update", [](Entities& entities,
                          const std::vector<Entity>& reports) { entities.update(reports); })
        .def("sample", &Entities::sample)
        .def("set_history", [](Entities& entities, const std::string& id, const Polyline& path,
                               std::size_t limit) { entities.set_history(id, path, limit); })
        .def("register_icon",
             [](Entities& entities, std::string key, unsigned width, unsigned height,
                py::bytes rgba) {
                 const auto pixels = static_cast<std::string>(rgba);
                 entities.register_icon(std::move(key),
                                        EntityIcon{width, height, {pixels.begin(), pixels.end()}});
             })
        .def("due", &Entities::due)
        .def("remove", &Entities::remove)
        .def("clear", &Entities::clear)
        .def("select", &Entities::select)
        .def("show", &Entities::show)
        .def("show_layer", &Entities::show_layer)
        .def("visible", &Entities::visible)
        .def("latest", [](const Entities& entities,
                          const std::string& id) { return entities.tracks().at(id).latest; })
        .def("display", [](const Entities& entities, const std::string& id) {
            return entities.tracks().at(id).display;
        });
}
