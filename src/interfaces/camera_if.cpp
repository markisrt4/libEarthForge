#include "earthforge/interfaces/camera_if.hpp"
#include <cmath>
#include <mathforge/geodesy/earth_model.hpp>
#include <numbers>
#include <stdexcept>

namespace earthforge {
double ground_metres_per_pixel(const MapCamera& view) noexcept {
    constexpr double radius_m = mathforge::equatorial_earth.radius_m;
    return 2 * std::numbers::pi * radius_m * std::cos(view.center.latitude_rad) /
           (512 * std::exp2(view.zoom_level));
}

CameraIf::~CameraIf() = default;

bool CameraIf::set_flight_view(const FlightView& pose) {
    return limits().flight && valid_point(pose.eye) && std::isfinite(pose.altitude_m) &&
           std::isfinite(pose.heading_rad) && std::isfinite(pose.roll_rad) &&
           std::abs(pose.pitch_rad) <= std::numbers::pi / 2 && apply_flight(pose);
}

bool CameraIf::set_view(const MapCamera& view) {
    if (!valid_point(view.center) || !std::isfinite(view.zoom_level) ||
        !std::isfinite(view.bearing_rad) || !std::isfinite(view.pitch_rad) || view.pitch_rad < 0 ||
        view.pitch_rad > std::numbers::pi / 2)
        throw std::invalid_argument("Invalid map camera pose");
    const auto range = limits();
    if (view.zoom_level < range.minimum_zoom_level || view.zoom_level > range.maximum_zoom_level ||
        std::abs(view.center.latitude_rad) > range.maximum_latitude_rad ||
        view.pitch_rad > range.maximum_tilt_rad)
        return false;
    return apply_view(view);
}
} // namespace earthforge
