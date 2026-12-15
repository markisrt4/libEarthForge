// ORC camera_controls.js and vehicle_follow.hpp, docs/OpenRoadCode-LICENSE.
#include "earthforge/camera/camera_controls.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge {
CameraControls::CameraControls(CameraIf& camera, MotionMath math, double maximum_tilt_rad)
    : camera_(camera), math_(math), maximum_tilt_rad_(maximum_tilt_rad) {
    if (!math.destination || !std::isfinite(maximum_tilt_rad) ||
        maximum_tilt_rad < 0 || maximum_tilt_rad > std::numbers::pi/2)
        throw std::invalid_argument("Invalid camera control settings");
    maximum_tilt_rad_ = std::min(maximum_tilt_rad_, camera.limits().maximum_tilt_rad);
}

bool CameraControls::orbit(double delta_rad) {
    if (!std::isfinite(delta_rad)) throw std::invalid_argument("Invalid orbit angle");
    auto pose = camera_.view();
    constexpr double turn = 2*std::numbers::pi;
    pose.bearing_rad = std::remainder(std::remainder(pose.bearing_rad, turn) +
                                     std::remainder(delta_rad, turn), turn);
    return camera_.set_view(pose);
}

bool CameraControls::tilt(double tilt_rad) {
    if (!std::isfinite(tilt_rad)) throw std::invalid_argument("Invalid tilt");
    auto pose = camera_.view();
    pose.pitch_rad = std::clamp(tilt_rad, 0.0, maximum_tilt_rad_);
    return camera_.set_view(pose);
}

bool CameraControls::pan(double right_m, double up_m) {
    const double distance_m = std::hypot(right_m, up_m);
    if (!std::isfinite(distance_m)) throw std::invalid_argument("Invalid pan displacement");
    if (distance_m == 0) return false;
    auto pose = camera_.view();
    const double bearing_rad = pose.bearing_rad + std::atan2(right_m, up_m);
    try {
        pose.center = math_.destination(pose.center, bearing_rad, distance_m);
    } catch (const std::runtime_error&) {
        return false;
    }
    if (!camera_.set_view(pose)) return false;
    suspend();
    return true;
}

void CameraControls::suspend() {
    aircraft_.clear();
    vehicle_.suspend();
}
void CameraControls::follow_vehicle() {
    aircraft_.clear();
    vehicle_.set_enabled(true);
}
void CameraControls::track_aircraft(std::string icao) {
    if (icao.empty()) throw std::invalid_argument("Missing aircraft identity");
    vehicle_.suspend();
    aircraft_ = std::move(icao);
}
void CameraControls::camera_update(bool follow) {
    if (!follow) suspend();
    else if (aircraft_.empty()) vehicle_.camera_update(true);
}
bool CameraControls::advance(const OverlaySnapshot& state) {
    if (vehicle_.enabled() && state.vehicle) return vehicle_.apply(camera_, *state.vehicle);
    if (!aircraft_.empty()) {
        for (const auto& plane : state.aircraft) {
            if (plane.icao != aircraft_) continue;
            auto pose = camera_.view();
            pose.center = plane.position;
            return camera_.set_view(pose);
        }
    }
    return true;
}
}
