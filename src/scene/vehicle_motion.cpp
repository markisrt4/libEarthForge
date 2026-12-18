// Adapted from ORC vehicle_motion.hpp and vehicle_follow.hpp, docs/OpenRoadCode-LICENSE.
#include "earthforge/scene/vehicle_motion.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace earthforge {
namespace {
constexpr double turn = 2 * std::numbers::pi;
double positive(double angle) {
    const double value = std::fmod(angle, turn);
    return value < 0 ? value + turn : value;
}
} // namespace
VehicleMotion::VehicleMotion(MotionMath math) : math_(math) {
    if (!math.distance_m || !math.destination)
        throw std::invalid_argument("Missing navigation operations");
}

void VehicleMotion::update(VehicleFrame fix, std::optional<double> course_rad,
                           std::optional<double> speed_m_s, bool smooth, double now_s) {
    if (!valid_point(fix.position) || !std::isfinite(fix.heading_rad.value_or(0)) ||
        !std::isfinite(course_rad.value_or(0)) || speed_m_s.value_or(0) < 0 ||
        !std::isfinite(speed_m_s.value_or(0) * 1.5))
        throw std::invalid_argument("Invalid vehicle fix");
    if (fix.heading_rad)
        fix.heading_rad = positive(*fix.heading_rad);
    sample(now_s);
    degraded_ = false;
    try {
        if (!display_ || !smooth || math_.distance_m(display_->position, fix.position) >= 75)
            display_ = fix;
    } catch (const std::runtime_error&) {
        degraded_ = true;
        smooth = false;
        display_ = fix;
    }
    if (!fix.heading_rad || !display_->heading_rad)
        display_->heading_rad = fix.heading_rad;
    fix_ = fix;
    fix_s_ = now_s;
    age_s_ = 0;
    course_rad_ = course_rad;
    speed_m_s_ = speed_m_s;
    smooth_ = smooth;
}

std::optional<VehicleFrame> VehicleMotion::sample(double now_s) {
    if (!std::isfinite(now_s) || (clock_s_ && now_s < *clock_s_))
        throw std::invalid_argument("Invalid vehicle timestamp");
    clock_s_ = now_s;
    if (!display_ || !smooth_)
        return display_;
    const double age_s = std::min(now_s - fix_s_, 1.5);
    if (age_s <= age_s_)
        return display_;
    auto target = fix_.position;
    try {
        if (course_rad_ && speed_m_s_.value_or(0) >= 1.5)
            target = math_.destination(target, *course_rad_, *speed_m_s_ * age_s);
    } catch (const std::runtime_error&) {
        degraded_ = true;
        smooth_ = false;
        display_ = fix_;
        return display_;
    }
    if (!valid_point(target))
        throw std::domain_error("Invalid predicted point");
    const double alpha = -std::expm1(-(age_s - age_s_) / 0.25);
    auto& point = display_->position;
    point.latitude_rad = std::lerp(point.latitude_rad, target.latitude_rad, alpha);
    const auto step = [alpha](double from, double to) {
        return from + alpha * std::remainder(to - from, turn);
    };
    point.longitude_rad = std::remainder(step(point.longitude_rad, target.longitude_rad), turn);
    if (display_->heading_rad && fix_.heading_rad)
        display_->heading_rad = positive(step(*display_->heading_rad, *fix_.heading_rad));
    age_s_ = age_s;
    return display_;
}

bool VehicleFollow::apply(CameraIf& camera, const VehicleFrame& frame) const {
    if (!enabled_)
        return false;
    auto pose = camera.view();
    pose.center = frame.position;
    return camera.set_view(pose);
}
} // namespace earthforge
