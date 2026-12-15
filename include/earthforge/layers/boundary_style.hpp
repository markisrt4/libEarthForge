// Adapted from OpenRoadCode boundary_overlay.js (see docs/OpenRoadCode-LICENSE).
#pragma once
#include "earthforge/interfaces/boundary_provider_if.hpp"
#include <cstdint>

namespace earthforge {
/** @brief Ground-clamped stroke with packed sRGB 0xRRGGBB and a repeating 16-bit mask. */
struct BoundaryStyle {
    std::uint32_t rgb;
    double opacity;
    double width_px;
    double dash_length_px;
    std::uint16_t dash_pattern;
    bool clamp_to_ground = true;

    bool operator==(const BoundaryStyle&) const = default;
};

/** @brief Resolve the common political boundary stroke.
 * @param kind Validated semantic category.
 * @param emphasized Highlight without changing the dash pattern.
 * @return Screen-space stroke parameters.
 */
constexpr BoundaryStyle boundary_style(BoundaryKind kind, bool emphasized) noexcept {
    const bool country = kind == BoundaryKind::country;
    const bool disputed = kind == BoundaryKind::disputed;
    return {
        emphasized ? 0x59d8ffu : country ? 0xf1f5f8u : disputed ? 0xffca72u : 0xe7eff6u,
        emphasized ? 0.9 : country ? 0.62 : disputed ? 0.7 : 0.45,
        emphasized ? 2.5 : country ? 1.8 : disputed ? 1.6 : 1.25,
        country ? 18.0 : 12.0,
        static_cast<std::uint16_t>(country ? 0x0fff : disputed ? 0x00ff : 0x000f)
    };
}
}
