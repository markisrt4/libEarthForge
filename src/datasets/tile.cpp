#include "earthforge/datasets/tile.hpp"
#include <cmath>
#include <numbers>

namespace earthforge {
bool GeographicExtent::contains(GeographicPoint point) const noexcept {
    if (!valid_point(point) || !valid_point(southwest) || !valid_point(northeast) ||
        point.latitude_rad < southwest.latitude_rad || point.latitude_rad > northeast.latitude_rad)
        return false;
    if (std::abs(point.latitude_rad) == std::numbers::pi / 2)
        return true;
    const auto west = southwest.longitude_rad, east = northeast.longitude_rad;
    auto covered = [=](double x) {
        return west <= east ? west <= x && x <= east : x >= west || x <= east;
    };
    const auto lon = point.longitude_rad;
    return covered(lon) || (std::abs(lon) == std::numbers::pi && covered(-lon));
}
} // namespace earthforge
