#include "earthforge/scene/vehicle_motion.hpp"
#include <pybind11/embed.h>

namespace earthforge {
namespace {
namespace py = pybind11;
constexpr double visual_radius_m = 6378137.0;
py::object point(const py::module_& geo, GeographicPoint p) {
    return geo.attr("GeoPoint")(p.latitude_rad, p.longitude_rad);
}
double distance(GeographicPoint a, GeographicPoint b) {
    py::gil_scoped_acquire guard;
    auto geo = py::module_::import("navigationforge.geospatial");
    return geo.attr("distance_m")(point(geo, a), point(geo, b)).cast<double>()
        * (visual_radius_m / geo.attr("EARTH_RADIUS_M").cast<double>());
}
GeographicPoint destination(GeographicPoint start, double bearing_rad, double distance_m) {
    py::gil_scoped_acquire guard;
    auto geo = py::module_::import("navigationforge.geospatial");
    auto result = geo.attr("destination")(point(geo, start), bearing_rad,
        distance_m * (geo.attr("EARTH_RADIUS_M").cast<double>() / visual_radius_m));
    return {result.attr("longitude_rad").cast<double>(), result.attr("latitude_rad").cast<double>()};
}
}
MotionMath navigation_math() { return {distance, destination}; }
}
