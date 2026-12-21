#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace earthforge::detail {
// Heights in WGS84 ellipsoid metres. Keep the outgoing mesh in the safety
// envelope until the replacement actually intersects below it.
struct Surface {
    std::optional<double> mesh;
    std::optional<double> source;
    double scale = 1;

    double floor(double previous) const {
        double result = mesh.value_or(std::max(previous, 9000.0 * scale));
        if (source)
            result = std::max(result, *source * scale);
        return result;
    }

    static double lift(double floor_m, double altitude, double margin) {
        return std::max(0.0, floor_m + margin - altitude);
    }
};

inline double horizon(double altitude) {
    constexpr double radius = 6400000;
    const double h = std::max(0.0, altitude);
    // Include the horizon of a 90 km peak (10x terrestrial relief).
    return std::sqrt(h * (2 * radius + h)) + 1100000;
}
} // namespace earthforge::detail
