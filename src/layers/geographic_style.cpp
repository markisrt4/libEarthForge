#include "road_paint.hpp"
#include "earthforge/layers/geographic_style.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace earthforge {
std::vector<GeographicDraw> geographic_draws(const Geography& scene, const Theme& theme,
                                             double zoom) {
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
                d = detail::road_paint(f.style(), zoom, &f);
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
