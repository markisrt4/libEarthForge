#pragma once
#include "earthforge/layers/geographic_style.hpp"
#include <algorithm>
#include <cmath>

namespace earthforge::detail {
// Default road paint before applying any per-view theme overrides.
inline GeographicDraw road_paint(MapFeature kind, double zoom, const GeographicFeature* feature) {
    using enum MapFeature;
    GeographicDraw d{feature, 0xb2bac0, 0.8, 1, false};
    switch (kind) {
    case freeway: {
        const double z = std::floor(zoom);
        const double width = z < 7    ? (z <= 4   ? 0.8
                                         : z == 5 ? 1.1
                                                  : 1.4)
                             : z < 10 ? std::lerp(1.8, 4., (z - 7) / 3)
                             : z < 14 ? std::lerp(4., 6.5, (z - 10) / 4)
                                      : std::lerp(6.5, 10., std::min(1., (z - 14) / 4));
        d = {feature, 0xefb674, 1, width, false};
        break;
    }
    case primary:
        d = {feature, 0xf2d59f, 0.76, 6, false};
        break;
    case secondary:
        d = {feature, 0xfaf8f3, 0.62, 4, false};
        break;
    case residential: {
        const double z = std::clamp(std::floor(zoom), 12.5, 18.);
        const double t = z < 15 ? (z - 12.5) / 2.5 : (z - 15) / 3;
        d = {feature, 0xffffff,
             0.48 * (z < 15 ? std::lerp(0.5, 0.72, t) : std::lerp(0.72, 1., t)),
             z < 15 ? std::lerp(0.45, 1.6, t) : std::lerp(1.6, 4.5, t), false};
        break;
    }
    case service:
        d = {feature, 0xf7f5f1, 0.36 * 0.65, 1.1, false};
        break;
    case paths:
        d = {feature, 0xc9c2b7, 0.36, 1.2, false};
        break;
    default:
        break;
    }
    return d;
}
} // namespace earthforge::detail
