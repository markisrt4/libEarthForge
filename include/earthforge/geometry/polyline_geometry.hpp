#pragma once
#include <compare>
#include <vector>
namespace earthforge {
/** @brief WGS84 geodetic coordinates, in radians, longitude first. */
struct GeographicPoint {
    double longitude_rad;
    double latitude_rad;
    auto operator<=>(const GeographicPoint&) const = default;
};
/** @brief Geographic line with at least two finite, valid points. */
using Polyline = std::vector<GeographicPoint>;
/** @brief Validate a WGS84 coordinate. @param point Coordinate in radians. @return Whether valid. */
bool valid_point(GeographicPoint point) noexcept;
}
