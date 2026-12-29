#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <cmath>
#include <mathforge/geodesy/earth_model.hpp>
#include <mathforge/geodesy/reference_frames.hpp>
#include <stdexcept>

namespace earthforge::detail {
/** @brief Locate the globe camera on WGS84 without changing its longitude alias.
 * @param eye_m Earth-centred, Earth-fixed position in metres.
 * @return Longitude and latitude in radians. The backend measures height along its own normal.
 */
inline GeographicPoint globe_eye_point(mathforge::Vector3 eye_m) {
    constexpr double a_m = mathforge::wgs84_a_m;
    constexpr double e2 = mathforge::wgs84_e2;
    const double b_m = a_m * std::sqrt(1 - e2);
    const double p_m = std::hypot(eye_m.x, eye_m.y);
    // MathForge canonicalizes +pi and collapses longitude near the rotation axis.
    const double lon = std::atan2(eye_m.y, eye_m.x);
    if (p_m >= 1e-8 && eye_m.magnitude() >= b_m) {
        try {
            return {lon, mathforge::ecef_to_geodetic(eye_m).latitude_rad};
        } catch (const std::invalid_argument&) {
            // A rejected or nonconvergent eye must not introduce a renderer exception.
        }
    }

    // Preserve five fixed updates near the axis and inside the inscribed sphere,
    // where the terrestrial solver can snap to a pole, reject or converge differently.
    double lat = std::atan2(eye_m.z, p_m * (1 - e2));
    for (int i = 0; i < 5; ++i) {
        const double sin_lat = std::sin(lat);
        const double n_m = a_m / std::sqrt(1 - e2 * sin_lat * sin_lat);
        lat = std::atan2(eye_m.z + e2 * n_m * sin_lat, p_m);
    }
    return {lon, lat};
}
} // namespace earthforge::detail
