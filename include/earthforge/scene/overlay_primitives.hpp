#pragma once
#include "earthforge/scene/overlays.hpp"
#include <span>

namespace earthforge {
/** @brief One marker (one vertex) or solid line, in draw order. */
struct OverlayPrimitive {
    std::span<const GeographicPoint> vertices;
    std::uint32_t rgb;
    double size_px;
    double opacity;
};
/** @brief Resolve the shared marker and stroke policy.
 * @param overlays Validated presentation state.
 * @return Primitives borrowing vertices until the next replacement or destruction.
 */
std::vector<OverlayPrimitive> overlay_primitives(const Overlays& overlays);
}
