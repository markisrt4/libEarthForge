#pragma once
#include "earthforge/geography/feature_model.hpp"
#include "earthforge/layers/theme.hpp"

namespace earthforge {
/** @brief Resolved scene primitive with a borrowed source and semantic paint. */
struct GeographicDraw {
    const GeographicFeature* feature; ///< Borrowed until snapshot release.
    std::uint32_t rgb;                ///< Straight sRGB.
    double opacity;                   ///< Coverage multiplier.
    double width_px;                  ///< Logical stroke width in pixels.
    bool extrude;                     ///< Draw a known vertical span at close zoom.
};
/** @brief Resolve shared LOD and paint, from local roads through boundaries.
 * @param scene Retained geometry. @param theme Per-view overrides. @param zoom Display level.
 * @return Ordered commands borrowing the snapshot.
 */
std::vector<GeographicDraw> geographic_draws(const Geography& scene, const Theme& theme,
                                             double zoom);
} // namespace earthforge
