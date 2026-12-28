// SPDX-License-Identifier: MIT
#include <earthforge/scene/vehicle_motion.hpp>
#include <cmath>
#include <iostream>
#include <numbers>

int main() {
    const auto math = earthforge::native_motion_math();
    const earthforge::GeographicPoint start{3.14159, 0.7};
    const auto end = math.destination(start, std::numbers::pi / 2, 100);
    const double distance = math.distance_m(start, end);
    if (!earthforge::valid_point(end) || end.longitude_rad >= 0 ||
        !std::isfinite(distance) || std::abs(distance - 100) > 1e-6)
        return 1;
    std::cout << "PASS installed EarthForge native motion: " << distance << " m\n";
}
