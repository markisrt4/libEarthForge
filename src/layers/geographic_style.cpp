#include "earthforge/layers/geographic_style.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace earthforge {
std::vector<GeographicDraw> geographic_draws(const Geography& scene, const Theme& theme,
                                             double zoom) {
    using enum MapFeature;
    std::vector<GeographicDraw> result;
    for (const auto& tile : scene.tiles())
        for (const auto& f : tile->content) {
            if (zoom < f.minimum_zoom || zoom >= f.maximum_zoom)
                continue;
            const auto paint = theme.resolve(f.style(), zoom);
            if (!paint.visible.value_or(true))
                continue;
            GeographicDraw d{&f, 0xb2bac0, 0.8, 1, false};
            if (auto p = std::get_if<PoliticalFeature>(&f.data)) {
                if (p->area)
                    continue;
                const auto s = boundary_style(p->kind, p->emphasized);
                d = {&f, s.rgb, s.opacity, s.width_px, false};
            } else if (auto b = std::get_if<BuildingFeature>(&f.data)) {
                d = {&f, 0xcbc6c0, 1, 1, b->height_m.has_value() && zoom >= 14};
            } else
                switch (f.style()) {
                case freeway: {
                    const double z = std::floor(zoom);
                    const double width = z < 7    ? (z <= 4   ? 0.8
                                                     : z == 5 ? 1.1
                                                              : 1.4)
                                         : z < 10 ? std::lerp(1.8, 4., (z - 7) / 3)
                                         : z < 14 ? std::lerp(4., 6.5, (z - 10) / 4)
                                                  : std::lerp(6.5, 10., std::min(1., (z - 14) / 4));
                    d = {&f, 0xefb674, 1, width, false};
                    break;
                }
                case primary:
                    d = {&f, 0xf2d59f, 0.76, 6, false};
                    break;
                case secondary:
                    d = {&f, 0xfaf8f3, 0.62, 4, false};
                    break;
                case residential: {
                    const double z = std::clamp(std::floor(zoom), 12.5, 18.);
                    const double t = z < 15 ? (z - 12.5) / 2.5 : (z - 15) / 3;
                    d = {&f, 0xffffff,
                         0.48 * (z < 15 ? std::lerp(0.5, 0.72, t) : std::lerp(0.72, 1., t)),
                         z < 15 ? std::lerp(0.45, 1.6, t) : std::lerp(1.6, 4.5, t), false};
                    break;
                }
                case service:
                    d = {&f, 0xf7f5f1, 0.36 * 0.65, 1.1, false};
                    break;
                case paths:
                    d = {&f, 0xc9c2b7, 0.36, 1.2, false};
                    break;
                default:
                    break;
                }
            d.rgb = paint.rgb.value_or(d.rgb);
            d.width_px = paint.width_px.value_or(d.width_px);
            d.opacity = paint.opacity.value_or(d.opacity);
            result.push_back(d);
        }
    auto rank = [](const GeographicDraw& d) {
        if (auto r = std::get_if<RoadFeature>(&d.feature->data))
            return std::pair{r->layer, -int(r->classification)};
        return std::pair{1000, int(d.feature->style())};
    };
    std::stable_sort(result.begin(), result.end(),
                     [&](auto a, auto b) { return rank(a) < rank(b); });
    return result;
}
} // namespace earthforge
