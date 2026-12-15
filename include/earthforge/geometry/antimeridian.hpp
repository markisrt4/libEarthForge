#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <span>

namespace earthforge {
/** @brief Split linear WGS84 display segments at the longitude seam.
 * @param path At least two valid positions in radians.
 * @return Ordered pieces with paired east and west crossing vertices.
 * @throws std::invalid_argument Invalid path.
 */
std::vector<Polyline> split_antimeridian(std::span<const GeographicPoint> path);
}
