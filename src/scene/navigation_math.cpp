// Aircraft modes follow ORC controllers/adsb/aircraft_camera_controller.py (MIT).
#include "earthforge/camera/navigation_runtime.hpp"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <numbers>
#include <pybind11/embed.h>
#include <stdexcept>

namespace earthforge {
namespace {
namespace py = pybind11;
constexpr double visual_radius_m = 6378137.0;

// Destroy Python exceptions and temporaries while the GIL is still held.
template <class Operation> auto with_python(Operation operation) {
    if (!Py_IsInitialized())
        throw std::runtime_error("Navigation interpreter is unavailable");
    py::gil_scoped_acquire guard;
    try {
        return operation(py::module_::import("navigationforge.geospatial"));
    } catch (const py::error_already_set& error) {
        throw std::runtime_error(error.what());
    }
}
py::object point(const py::module_& geo, GeographicPoint p) {
    return geo.attr("GeoPoint")(p.latitude_rad, p.longitude_rad);
}
double distance(GeographicPoint a, GeographicPoint b) {
    return with_python([&](const py::module_& geo) {
        return geo.attr("distance_m")(point(geo, a), point(geo, b)).cast<double>() *
               (visual_radius_m / geo.attr("EARTH_RADIUS_M").cast<double>());
    });
}
GeographicPoint destination(GeographicPoint start, double bearing_rad, double distance_m) {
    return with_python([&](const py::module_& geo) {
        auto result = geo.attr("destination")(
            point(geo, start), bearing_rad,
            distance_m * (geo.attr("EARTH_RADIUS_M").cast<double>() / visual_radius_m));
        return GeographicPoint{result.attr("longitude_rad").cast<double>(),
                               result.attr("latitude_rad").cast<double>()};
    });
}
} // namespace

std::unique_ptr<NavigationRuntime> NavigationRuntime::start(std::string& error) {
    error.clear();
    auto runtime = std::unique_ptr<NavigationRuntime>(new NavigationRuntime);
    try {
        if (!Py_IsInitialized()) {
            const char* interpreter = std::getenv("EARTHFORGE_RUNTIME_PYTHON");
            if (!interpreter || !*interpreter)
                interpreter = EARTHFORGE_PYTHON;
            if (!std::filesystem::exists(interpreter))
                throw std::runtime_error(
                    "Configured Python is missing. Reconfigure the navigation build.");
            PyConfig config;
            PyConfig_InitIsolatedConfig(&config);
            config.install_signal_handlers = 0;
            config.parse_argv = 0;
            auto status = PyConfig_SetBytesString(&config, &config.program_name, interpreter);
            if (!PyStatus_Exception(status))
                status = PyConfig_SetBytesString(&config, &config.executable, interpreter);
            if (PyStatus_Exception(status)) {
                PyConfig_Clear(&config);
                throw std::runtime_error("Unable to configure the Python interpreter");
            }
            const char* argv[] = {interpreter};
            py::initialize_interpreter(&config, 1, argv, false);
            runtime->owned_ = true;
        }
        with_python([](const py::module_& geo) {
            auto camera = py::module_::import("navigationforge.camera");
            for (auto name :
                 {"GeoPoint", "AltitudeReference", "distance_m", "destination", "EARTH_RADIUS_M"})
                if (!py::hasattr(geo, name))
                    throw std::runtime_error("Incomplete geospatial module");
            for (auto name : {"cockpit_pose", "chase_pose", "orbit_pose"})
                if (!py::hasattr(camera, name))
                    throw std::runtime_error("Incomplete camera module");
        });
        if (runtime->owned_)
            runtime->thread_state_ = PyEval_SaveThread();
        return runtime;
    } catch (const std::exception& failure) {
        error = failure.what();
        return {};
    }
}
NavigationRuntime::~NavigationRuntime() {
    if (owned_ && Py_IsInitialized()) {
        if (thread_state_)
            PyEval_RestoreThread(static_cast<PyThreadState*>(thread_state_));
        py::finalize_interpreter();
    }
}
MotionMath navigation_math() { return {distance, destination}; }

FlightView navigation_flight_view(const Aircraft& plane, FlightMode mode, double elapsed_s) {
    if (!plane.altitude || plane.altitude->reference != AltitudeReference::ellipsoid ||
        !std::isfinite(elapsed_s) || elapsed_s < 0)
        throw std::runtime_error("Missing ellipsoid height or invalid orbit time");
    return with_python([&](const py::module_& geo) {
        auto camera = py::module_::import("navigationforge.camera");
        auto target = geo.attr("GeoPoint")(plane.position.latitude_rad,
                                           plane.position.longitude_rad, plane.altitude->altitude_m,
                                           geo.attr("AltitudeReference").attr("ELLIPSOID"));
        py::object pose;
        if (mode == FlightMode::cockpit) {
            if (!plane.roll_rad || !plane.pitch_rad || !plane.heading_rad)
                throw std::runtime_error("Missing cockpit attitude");
            auto quaternion = py::module_::import("navigationforge.orientation").attr("Quaternion");
            auto attitude = quaternion.attr("from_euler")(*plane.roll_rad, *plane.pitch_rad,
                                                          *plane.heading_rad);
            pose = camera.attr("cockpit_pose")(target, attitude);
        } else {
            auto course = plane.course_rad ? plane.course_rad : plane.heading_rad;
            if (!course)
                throw std::runtime_error("Missing aircraft course");
            if (mode == FlightMode::chase)
                pose = camera.attr("chase_pose")(target, *course);
            else if (mode == FlightMode::orbit) {
                constexpr double pi = std::numbers::pi;
                pose = camera.attr("orbit_pose")(
                    target,
                    py::arg("azimuth_rad") = *course + pi + std::fmod(elapsed_s, 32.0) * pi / 16,
                    py::arg("range_m") = std::hypot(430.0, 315.0),
                    py::arg("elevation_rad") = std::atan2(315.0, 430.0));
            } else
                throw std::runtime_error("Unknown flight mode");
        }
        auto eye = pose.attr("position");
        auto angles = pose.attr("orientation").attr("to_euler")().cast<py::tuple>();
        return FlightView{
            {eye.attr("longitude_rad").cast<double>(), eye.attr("latitude_rad").cast<double>()},
            eye.attr("altitude_m").cast<double>(),
            angles[2].cast<double>(),
            angles[1].cast<double>(),
            angles[0].cast<double>()};
    });
}
} // namespace earthforge
