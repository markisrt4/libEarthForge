#include "earthforge/geometry/antimeridian.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace {
constexpr double pi = std::numbers::pi;
bool pole(GeographicPoint p) { return std::abs(p.latitude_rad) == pi / 2; }
} // namespace
GeographicPoint topology_point(GeographicPoint point) noexcept {
    if (pole(point))
        point.longitude_rad = 0;
    else if (point.longitude_rad == pi)
        point.longitude_rad = -pi;
    return point;
}

std::vector<Polyline> split_antimeridian(std::span<const GeographicPoint> path) {
    if (path.size() < 2 || !std::all_of(path.begin(), path.end(), valid_point))
        throw std::invalid_argument("Invalid geographic line");
    std::vector<Polyline> pieces;
    // A pole has a different map projection on each incident meridian.
    // Join only when the projected endpoints coincide, even at the seam.
    auto append = [&](GeographicPoint a, GeographicPoint b) {
        if (a == b)
            return;
        if (pieces.empty() || pieces.back().back() != a)
            pieces.push_back({a});
        pieces.back().push_back(b);
    };
    for (std::size_t i = 1; i < path.size(); ++i) {
        auto a = path[i - 1], b = path[i];
        if (topology_point(a) == topology_point(b))
            continue;
        if (pole(a) && !pole(b))
            a.longitude_rad = b.longitude_rad;
        if (pole(b))
            b.longitude_rad = a.longitude_rad;
        if (std::abs(a.longitude_rad) == pi && std::abs(b.longitude_rad) == pi) {
            if (!pieces.empty() && std::abs(pieces.back().back().longitude_rad) == pi)
                a.longitude_rad = pieces.back().back().longitude_rad;
            b.longitude_rad = a.longitude_rad;
        }
        if (std::abs(b.longitude_rad - a.longitude_rad) <= pi) {
            append(a, b);
            continue;
        }
        const double seam = std::copysign(pi, a.longitude_rad);
        if (a.longitude_rad == seam) {
            append({-seam, a.latitude_rad}, b);
        } else if (b.longitude_rad == -seam) {
            append(a, {seam, b.latitude_rad});
        } else {
            const double left = pi - std::abs(a.longitude_rad);
            const double right = pi - std::abs(b.longitude_rad);
            const double latitude =
                std::lerp(a.latitude_rad, b.latitude_rad, left / (left + right));
            append(a, {seam, latitude});
            append({-seam, latitude}, b);
        }
    }
    return pieces;
}
} // namespace earthforge
