// ORC camera_controls.js and vehicle_follow.hpp, docs/OpenRoadCode-LICENSE.
#include "earthforge/camera/camera_controls.hpp"
#include <mathforge/core/angles.hpp>
#include <mathforge/geodesy/mercator.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge {
CameraControls::CameraControls(CameraIf& camera, MotionMath math, double maximum_tilt_rad)
    : camera_(camera), math_(math), maximum_tilt_rad_(maximum_tilt_rad) {
    if (!math.destination || !std::isfinite(maximum_tilt_rad) || maximum_tilt_rad < 0 ||
        maximum_tilt_rad > std::numbers::pi / 2)
        throw std::invalid_argument("Invalid camera control settings");
    maximum_tilt_rad_ = std::min(maximum_tilt_rad_, camera.limits().maximum_tilt_rad);
}

bool CameraControls::orbit(double delta_rad) {
    if (!std::isfinite(delta_rad))
        throw std::invalid_argument("Invalid orbit angle");
    auto pose = camera_.view();
    pose.bearing_rad = mathforge::remainder_angle(
        mathforge::remainder_angle(pose.bearing_rad) +
        mathforge::remainder_angle(delta_rad));
    return camera_.set_view(pose);
}

bool CameraControls::tilt(double tilt_rad) {
    if (!std::isfinite(tilt_rad))
        throw std::invalid_argument("Invalid tilt");
    auto pose = camera_.view();
    pose.pitch_rad = std::clamp(tilt_rad, 0.0, maximum_tilt_rad_);
    return camera_.set_view(pose);
}

bool CameraControls::pan(double right_m, double up_m) {
    const double distance_m = std::hypot(right_m, up_m);
    if (!std::isfinite(distance_m))
        throw std::invalid_argument("Invalid pan displacement");
    if (distance_m == 0)
        return false;
    auto pose = camera_.view();
    const double bearing_rad = pose.bearing_rad + std::atan2(right_m, up_m);
    try {
        pose.center = math_.destination(pose.center, bearing_rad, distance_m);
    } catch (const std::runtime_error&) {
        return false;
    }
    if (!camera_.set_view(pose))
        return false;
    suspend();
    return true;
}

bool CameraControls::zoom(double delta) {
    if (!std::isfinite(delta))
        throw std::invalid_argument("Invalid zoom delta");
    auto pose = camera_.view();
    const auto limits = camera_.limits();
    pose.zoom_level =
        std::clamp(pose.zoom_level + delta, limits.minimum_zoom_level, limits.maximum_zoom_level);
    return camera_.set_view(pose);
}

bool CameraControls::fit_bounds(GeographicPoint southwest, GeographicPoint northeast, double width,
                                double height, double padding) {
    if (!valid_point(southwest) || !valid_point(northeast) ||
        southwest.latitude_rad > northeast.latitude_rad || !std::isfinite(width) ||
        !std::isfinite(height) || !std::isfinite(padding) || padding < 0 || width <= 2 * padding ||
        height <= 2 * padding)
        return false;
    constexpr double pi = std::numbers::pi;
    constexpr double turn = 2 * pi;
    const double latitude_limit =
        std::min(camera_.limits().maximum_latitude_rad, mathforge::clip_web_mercator_latitude(pi / 2));
    if (southwest.latitude_rad < -latitude_limit || northeast.latitude_rad > latitude_limit)
        return false;
    const double south = mathforge::mercator_ordinate(southwest.latitude_rad);
    const double north = mathforge::mercator_ordinate(northeast.latitude_rad);
    double span = northeast.longitude_rad - southwest.longitude_rad;
    if (span < 0)
        span += turn;
    const double horizontal = span > 0 ? (width - 2 * padding) * turn / (512 * span)
                                       : std::numeric_limits<double>::infinity();
    const double vertical = north > south ? (height - 2 * padding) * turn / (512 * (north - south))
                                          : std::numeric_limits<double>::infinity();
    const auto limits = camera_.limits();
    const double zoom =
        std::min(std::log2(std::min(horizontal, vertical)), limits.maximum_zoom_level);
    if (!std::isfinite(zoom) || zoom < limits.minimum_zoom_level)
        return false;
    return reset_view({{mathforge::remainder_angle(southwest.longitude_rad + span / 2),
                        mathforge::inverse_mercator_ordinate((south + north) / 2)},
                       zoom,
                       0,
                       0});
}

bool CameraControls::north() {
    auto pose = camera_.view();
    pose.bearing_rad = 0;
    return reset_view(pose);
}

bool CameraControls::reset_view(const MapCamera& view) {
    if (!camera_.set_view(view))
        return false;
    suspend();
    return true;
}

bool CameraControls::drag_pixels(double dx, double dy) {
    const double scale = ground_metres_per_pixel(camera_.view());
    return pan(-dx * scale, dy * scale);
}

void CameraControls::suspend() {
    target_id_.clear();
    vehicle_.suspend();
}
void CameraControls::follow_vehicle() {
    target_id_.clear();
    vehicle_.set_enabled(true);
}
void CameraControls::track_aircraft(std::string icao) { track_entity(std::move(icao)); }
void CameraControls::track_entity(std::string id) {
    if (id.empty())
        throw std::invalid_argument("Missing entity identity");
    vehicle_.suspend();
    target_id_ = std::move(id);
}
void CameraControls::camera_update(bool follow) {
    if (!follow)
        suspend();
    else if (target_id_.empty())
        vehicle_.camera_update(true);
}
bool CameraControls::advance_entities(const Entities& entities) {
    const auto it = entities.tracks().find(target_id_);
    if (it == entities.tracks().end())
        return true;
    const auto& e = it->second.display;
    if (!e.visible || !entities.visible(e.layer))
        return true;
    auto pose = camera_.view();
    pose.center = e.position;
    return camera_.set_view(pose);
}
bool CameraControls::advance(const OverlaySnapshot& state) {
    if (vehicle_.enabled() && state.vehicle)
        return vehicle_.apply(camera_, *state.vehicle);
    if (!target_id_.empty()) {
        for (const auto& plane : state.aircraft) {
            if (plane.icao != target_id_)
                continue;
            auto pose = camera_.view();
            pose.center = plane.position;
            return camera_.set_view(pose);
        }
    }
    return true;
}
} // namespace earthforge
