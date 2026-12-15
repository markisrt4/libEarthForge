// ORC component_test/vehicle_motion_cli.cpp cases, docs/OpenRoadCode-LICENSE.
#include "earthforge/scene/vehicle_motion.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#ifdef EARTHFORGE_NAVIGATION
#include <pybind11/embed.h>
#endif

using namespace earthforge;
namespace {
struct Camera final : CameraIf {
    MapCamera pose{{}, 14, 1, 0.5};
    MapCamera view() const override { return pose; }
    bool apply_view(const MapCamera& request) override { pose = request; return true; }
};
}
int main() {
    constexpr double pi = std::numbers::pi;
#ifdef EARTHFORGE_NAVIGATION
    pybind11::scoped_interpreter interpreter;
    auto math = navigation_math();
#else
    // Equatorial eastbound test double only.
    MotionMath math{
        [](GeographicPoint a, GeographicPoint b) {
            return std::abs(a.longitude_rad - b.longitude_rad) * 6378137;
        },
        [](GeographicPoint a, double, double metres) {
            return GeographicPoint{std::remainder(a.longitude_rad + metres / 6378137,
                                                   2 * std::numbers::pi), 0};
        }};
#endif
    VehicleMotion moving(math);
    if (moving.sample(0)) return 1;
    moving.update({{}, 2*pi-0.01}, pi/2, 10, true, 0);
    double previous = 0;
    for (int i = 1; i <= 60; ++i) {
        const auto frame = moving.sample(i / 60.0);
        if (!frame || frame->position.longitude_rad <= previous) return 2;
        previous = frame->position.longitude_rad;
    }
    moving.update({{10.0/6378137,0}, 0.01}, pi/2, 10, true, 1);
    if (moving.sample(1)->position.longitude_rad != previous ||
        *moving.sample(1.1)->heading_rad <= 2*pi-0.01) return 3;
    auto expired = moving.sample(2.5);
    if (moving.sample(100) != expired) return 4;
    moving.update({{0.01,0}, {}}, {}, {}, true, 101);
    if (moving.sample(101)->heading_rad || moving.sample(101)->position.longitude_rad != 0.01)
        return 5;
    moving.update({{pi-0.000001,0}, {}}, pi/2, 30, true, 102);
    if (moving.sample(103)->position.longitude_rad > -3) return 6;
    moving.update({{}, {}}, pi/2, 30, false, 104);
    if (moving.sample(105)->position != GeographicPoint{}) return 7;
    try {
        moving.update({{}, {}}, {}, std::numeric_limits<double>::infinity(), true, 106);
        return 8;
    } catch (const std::invalid_argument&) {}
    Camera camera;
    VehicleFollow follow;
    follow.camera_update(true);
    if (!follow.apply(camera, *expired) || camera.pose.center != expired->position ||
        camera.pose.zoom_level != 14 || camera.pose.bearing_rad != 1) return 9;
    follow.suspend();
    follow.camera_update(true);
    if (follow.enabled()) return 10;
    follow.set_enabled(true);
    if (!follow.enabled()) return 11;
    follow.camera_update(false);
    follow.camera_update(true);
    if (follow.enabled()) return 12;
}
