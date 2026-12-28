// SPDX-License-Identifier: MIT
#include <cmath>
#include <mathforge/core/angles.hpp>
#include <mathforge/geometry/quaternion.hpp>
#include <mathforge/geodesy/spherical.hpp>

int main() {
    const auto angle = mathforge::wrap_signed(0.5);
    const auto rotation = mathforge::Quaternion::from_euler(0.0, 0.0, angle);
    const auto vector = rotation.rotate({1.0, 0.0, 0.0});
    const mathforge::GeodeticPoint first{};
    const mathforge::GeodeticPoint second{.latitude_rad = 0.0, .longitude_rad = 0.01};
    const auto distance = mathforge::distance_m(
        first, second, mathforge::mean_earth);
    return std::abs(vector.x - std::cos(0.5)) < 1e-12 &&
           std::abs(distance - 63710.088) < 1e-6 ? 0 : 1;
}
