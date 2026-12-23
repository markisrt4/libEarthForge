#pragma once
#include <compare>
#include <vector>
/** @brief Backend-independent geographic presentation and native renderer adapters. */
namespace earthforge {
/** @brief WGS84 geodetic coordinates, in radians, longitude first. */
struct GeographicPoint {
    double longitude_rad; ///< East-positive angle from Greenwich in [-pi, pi].
    double latitude_rad;  ///< North-positive geodetic latitude in [-pi/2, pi/2].
    /** @brief Compare stored values exactly.
     * @param other Value in the same representation.
     * @return Lexicographic ordering.
     */
    auto operator<=>(const GeographicPoint& other) const = default;
};
/** @brief Geographic line with at least two finite, valid points. */
using Polyline = std::vector<GeographicPoint>;
/** @brief Validate a WGS84 coordinate. @param point Coordinate in radians. @return Whether valid.
 */
bool valid_point(GeographicPoint point) noexcept;
} // namespace earthforge
