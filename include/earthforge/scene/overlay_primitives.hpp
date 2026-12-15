#pragma once
#include "earthforge/scene/overlays.hpp"
#include <span>

namespace earthforge {
/** @brief One marker (one vertex) or solid line, in draw order. */
struct OverlayPrimitive {
    std::span<const GeographicPoint> vertices; ///< Borrowed WGS84 point or line in radians.
    std::uint32_t rgb; ///< Packed sRGB color.
    double size_px; ///< Diameter or line width in pixels.
    double opacity; ///< Coverage multiplier from zero to one.
    /** @brief Vehicle chevron rotation clockwise from north, absent for ordinary primitives. */
    std::optional<double> vehicle_heading_rad = std::nullopt;
};
/** @brief Resolve the shared marker and stroke policy.
 * @param overlays Validated presentation state.
 * @return Primitives borrowing vertices until the next replacement or destruction.
 */
std::vector<OverlayPrimitive> overlay_primitives(const Overlays& overlays);
}
