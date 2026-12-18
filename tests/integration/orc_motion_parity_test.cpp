// The reference implementation is included from an unmodified OpenRoadCode checkout.
#include "../failure.hpp"
#include "earthforge/camera/navigation_runtime.hpp"
#include <cmath>
#include <iostream>
#include <numbers>
#include <vehicle_motion.hpp>

int main() {
    std::string error;
    auto runtime = earthforge::NavigationRuntime::start(error);
    if (!runtime) {
        std::cerr << error << '\n';
        return earthforge::test_failure(1);
    }
    orc::VehicleMotion reference;
    earthforge::VehicleMotion port(earthforge::navigation_math());
    constexpr double rad = std::numbers::pi / 180;
    auto update = [&](double lon_deg, double heading_deg, double speed_m_s, bool smooth,
                      double time_s) {
        reference.update(0, lon_deg, heading_deg, 90, speed_m_s, smooth, time_s);
        port.update({{lon_deg * rad, 0}, heading_deg * rad}, 90 * rad, speed_m_s, smooth, time_s);
    };
    auto matches = [&](double time_s) {
        const auto expected = reference.sample(time_s);
        const auto actual = port.sample(time_s);
        if (!expected || !actual || port.degraded() ||
            expected->heading.has_value() != actual->heading_rad.has_value()) {
            std::cerr << "Motion state or heading availability differs at " << time_s << " s\n";
            return false;
        }
        const auto close = [&](double degrees, double radians) {
            return std::abs(std::remainder(degrees * rad - radians, 2 * std::numbers::pi)) < 1e-11;
        };
        if (!close(expected->longitude, actual->position.longitude_rad) ||
            !close(expected->latitude, actual->position.latitude_rad) ||
            (expected->heading && !close(*expected->heading, *actual->heading_rad))) {
            std::cerr << "ORC parity at " << time_s << " s exceeded 1e-11 rad tolerance"
                      << " (longitude, latitude, heading residuals in rad): "
                      << std::remainder(expected->longitude * rad - actual->position.longitude_rad,
                                        2 * std::numbers::pi)
                      << ", " << expected->latitude * rad - actual->position.latitude_rad << ", "
                      << std::remainder(expected->heading.value_or(0) * rad -
                                            actual->heading_rad.value_or(0),
                                        2 * std::numbers::pi)
                      << '\n';
            return false;
        }
        return true;
    };
    update(179.9999, 359, 30, true, 0);
    for (int i = 1; i <= 60; ++i)
        if (!matches(i / 60.0))
            return earthforge::test_failure(2);
    update(-179.9998, 1, 1.5, true, 1);
    for (int i = 0; i <= 120; ++i)
        if (!matches(1 + i / 60.0))
            return earthforge::test_failure(3);
    update(1, 90, 1.49, true, 4);
    if (!matches(4) || !matches(6))
        return earthforge::test_failure(4);
    update(2, 120, 20, false, 7);
    if (!matches(8))
        return earthforge::test_failure(5);
    reference.update(79, -15, {}, 270, 40, true, 9);
    port.update({{-15 * rad, 79 * rad}, {}}, 270 * rad, 40, true, 9);
    for (double t : {9.0, 9.001, 9.15, 9.4})
        if (!matches(t))
            return earthforge::test_failure(6);
    reference.update(79, -15.0005, 355, {}, 40, true, 9.4);
    port.update({{-15.0005 * rad, 79 * rad}, 355 * rad}, {}, 40, true, 9.4);
    if (!matches(9.4) || !matches(9.45))
        return earthforge::test_failure(7);
    reference.update(79, -15.0006, 5, 45, {}, true, 9.46);
    port.update({{-15.0006 * rad, 79 * rad}, 5 * rad}, 45 * rad, {}, true, 9.46);
    for (double t : {9.46, 9.5, 9.95, 10.96, 15.0})
        if (!matches(t))
            return earthforge::test_failure(8);
}
