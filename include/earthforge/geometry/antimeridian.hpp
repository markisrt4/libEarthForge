#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <span>

namespace earthforge {
/** @brief Canonicalize physically identical seam and pole coordinates for edge matching.
 * @param point Valid WGS84 coordinate in radians.
 * @return Identity key independent of the chosen display meridian.
 */
GeographicPoint topology_point(GeographicPoint point) noexcept;
/** @brief Split linear WGS84 display segments at the longitude seam.
 * @param path At least two valid positions in radians.
 * @return Ordered pieces with paired east and west crossing vertices.
 * @throws std::invalid_argument Invalid path.
 */
std::vector<Polyline> split_antimeridian(std::span<const GeographicPoint> path);
} // namespace earthforge
