#pragma once
#include <numbers>

namespace earthforge::fixtures {
/// Independent samples from an equatorial fix at t=0 on the native 6378137 m sphere.
/// Offset = signed travel / radius times (1 - exp(-age_s / 0.25)), capped at 1.5 s.
struct MotionReference {
    const char* id;                ///< Fixture identifier.
    double longitude_rad;          ///< Initial longitude in radians.
    double course_rad;             ///< Travel course in radians.
    double speed_m_s;              ///< Travel speed in metres per second.
    double time_s;                 ///< Elapsed time in seconds.
    double expected_longitude_rad; ///< Expected longitude in radians.
};

inline constexpr double half_pi = std::numbers::pi / 2;
inline constexpr MotionReference motion[] = {
    {"east", 0, half_pi, 10, 0.25, 2.477684936951643e-7},
    {"west", 0, 3 * half_pi, 10, 1, -0.0000015391396596079166},
    {"east_seam", 3.141592, half_pi, 30, 1, -3.1415886897606073},
    {"west_seam", -3.141592, 3 * half_pi, 30, 1, 3.1415886897606073},
    {"threshold", 0, half_pi, 1.5, 1, 2.308709489411875e-7},
    {"stationary", 0, half_pi, 1.49, 1, 0},
    {"expiry", 0, half_pi, 10, 1.5, 0.0000023459544248344},
    {"expired", 0, half_pi, 10, 30, 0.0000023459544248344},
};
} // namespace earthforge::fixtures
