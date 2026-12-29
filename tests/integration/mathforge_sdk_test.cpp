// SPDX-License-Identifier: MIT
#include <array>
#include <cmath>
#include <mathforge/core/angles.hpp>
#include <mathforge/geometry/quaternion.hpp>
#include <mathforge/geodesy/mercator.hpp>
#include <mathforge/geodesy/spherical.hpp>
#include <mathforge/statistics/descriptive.hpp>
#include <numbers>

int main() {
    // Buffered tile coordinates must survive inversion without wrapping or clipping.
    constexpr double pi = std::numbers::pi;
    for (double edge : {-0.125, 1.125}) {
        const auto point = mathforge::inverse_normalized_mercator({edge, edge});
        if (!(std::abs(point.longitude_rad - pi * (2 * edge - 1)) < 1e-13 &&
              std::abs(point.latitude_rad - std::atan(std::sinh(pi * (1 - 2 * edge)))) < 1e-13))
            return 1;
    }
    const auto angle = mathforge::wrap_signed(0.5);
    const auto rotation = mathforge::Quaternion::from_euler(0.0, 0.0, angle);
    const auto vector = rotation.rotate({1.0, 0.0, 0.0});
    const mathforge::GeodeticPoint first{};
    const mathforge::GeodeticPoint second{.latitude_rad = 0.0, .longitude_rad = 0.01};
    const auto distance = mathforge::distance_m(
        first, second, mathforge::mean_earth);
    const std::array samples{4.0, 1.0, 3.0, 2.0};
    const auto stats = mathforge::summarize(samples);
    return stats.p50 == 2.0 && stats.p95 == 4.0 && stats.maximum == 4.0 &&
           std::abs(vector.x - std::cos(0.5)) < 1e-12 &&
           std::abs(distance - 63710.088) < 1e-6 ? 0 : 1;
}
