#pragma once
#include "earthforge/scene/layer_layout.hpp"
#include "earthforge/scene/overlays.hpp"
#include <span>

namespace earthforge {
/** @brief One marker (one vertex) or solid line, in draw order. */
struct OverlayPrimitive {
    std::span<const GeographicPoint> vertices; ///< Borrowed WGS84 point or line in radians.
    std::uint32_t rgb;                         ///< Packed sRGB color.
    double size_px;                            ///< Diameter or line width in pixels.
    double opacity;                            ///< Coverage multiplier from zero to one.
    /** @brief Vehicle chevron rotation clockwise from north, absent for ordinary primitives. */
    std::optional<double> vehicle_heading_rad = std::nullopt;
    Layer layer = Layer::route; ///< Source layer.
    std::string_view id{};      ///< Stable identity borrowed from the snapshot.
    double height_m = 0;        ///< Height above the WGS84 ellipsoid for elevated markers.
    std::shared_ptr<const EntityIcon> icon{}; ///< Optional immutable artwork.
    std::string_view icon_key{};              ///< Borrowed sprite identity.
    std::string_view label{};                 ///< Borrowed display caption.
    std::optional<double> heading_rad{};      ///< Generic rotation clockwise from true north.
    int priority = 0;                         ///< Logical entity layer.
};
/** @brief Resolve visible generic tracks without a legacy snapshot.
 * @param inventory Scene-owned tracks. @param layout Shared group order and visibility.
 * @return Primitives borrowing geometry until inventory mutation.
 */
std::vector<OverlayPrimitive> entity_primitives(const Entities& inventory,
                                                const LayerLayout& layout = {});
/** @brief Resolve the shared marker and stroke policy.
 * @param overlays Validated presentation state.
 * @param layout Visibility and stacking order.
 * @return Primitives borrowing vertices until the next replacement or destruction.
 */
std::vector<OverlayPrimitive> overlay_primitives(const Overlays& overlays,
                                                 const LayerLayout& layout = {});
} // namespace earthforge
