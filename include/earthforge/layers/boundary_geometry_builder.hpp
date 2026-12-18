#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
namespace earthforge {
/** @brief Select all unique edges or only edges shared by distinct regions. */
enum class BoundaryEdges { all, shared };
/** @brief Rings belonging to one administrative region. */
using BoundaryRings = std::vector<Polyline>;
/** @brief Build deterministic maximal nonbranching paths from region rings.
 * @param regions Closed rings in SI radians, grouped by region.
 * @param selection Edge selection policy.
 * @return Deduplicated paths, including closed cycles.
 * @throws std::invalid_argument Invalid coordinates or unclosed rings.
 */
std::vector<Polyline> build_boundary_paths(const std::vector<BoundaryRings>& regions,
                                           BoundaryEdges selection);
} // namespace earthforge
