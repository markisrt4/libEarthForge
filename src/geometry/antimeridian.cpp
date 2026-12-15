#include "earthforge/geometry/antimeridian.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge {
std::vector<Polyline> split_antimeridian(std::span<const GeographicPoint> path) {
    constexpr double pi = std::numbers::pi;
    if (path.size() < 2 || !std::all_of(path.begin(), path.end(), valid_point))
        throw std::invalid_argument("Invalid geographic line");
    std::vector<Polyline> pieces;
    Polyline line{path.front()};
    for (auto b : path.subspan(1)) {
        const auto a = line.back();
        const double delta = b.longitude_rad - a.longitude_rad;
        if (std::abs(delta) > pi) {
            const double seam = std::copysign(pi, a.longitude_rad);
            const double width = delta + 2*seam;
            const double t = width == 0 ? 0 : std::clamp((seam-a.longitude_rad)/width, 0.0, 1.0);
            const double latitude = std::lerp(a.latitude_rad,b.latitude_rad,t);
            if (a.longitude_rad != seam) line.push_back({seam,latitude});
            if (line.size() > 1) pieces.push_back(std::move(line));
            line = {{-seam,latitude}};
        }
        if (line.back() != b) line.push_back(b);
    }
    if (line.size() > 1) pieces.push_back(std::move(line));
    return pieces;
}
}
