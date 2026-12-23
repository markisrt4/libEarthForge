#include "earthforge/layers/theme.hpp"
#include <cmath>
#include <stdexcept>

namespace earthforge {
namespace {
/** @brief Apply only explicitly supplied properties.
 * @param dst Accumulated paint updated in place.
 * @param src Overrides at this stop.
 */
void merge(Paint& dst, const Paint& src) {
    if (src.rgb)
        dst.rgb = src.rgb;
    if (src.opacity)
        dst.opacity = src.opacity;
    if (src.width_px)
        dst.width_px = src.width_px;
    if (src.visible)
        dst.visible = src.visible;
}
} // namespace
void Theme::set(MapFeature f, Paint p, double zoom) {
    if (f < MapFeature::background || f >= MapFeature::count || !(zoom >= 0 && zoom <= 32) ||
        p.rgb.value_or(0) > 0xffffff ||
        !(p.opacity.value_or(1) >= 0 && p.opacity.value_or(1) <= 1) ||
        !(p.width_px.value_or(1) > 0 && p.width_px.value_or(1) <= 1024))
        throw std::invalid_argument("Invalid theme property");
    if (p != Paint{})
        merge(rules_[f][zoom], p);
}
void Theme::reset(MapFeature feature, StyleProperty property) {
    const auto it = rules_.find(feature);
    if (it == rules_.end())
        return;
    for (auto& [zoom, p] : it->second) {
        switch (property) {
        case StyleProperty::color:
            p.rgb.reset();
            break;
        case StyleProperty::opacity:
            p.opacity.reset();
            break;
        case StyleProperty::width:
            p.width_px.reset();
            break;
        case StyleProperty::visibility:
            p.visible.reset();
            break;
        }
    }
    std::erase_if(it->second, [](const auto& stop) { return stop.second == Paint{}; });
    if (it->second.empty())
        rules_.erase(it);
}
Paint Theme::resolve(MapFeature f, double zoom) const {
    if (!std::isfinite(zoom))
        throw std::invalid_argument("Invalid zoom");
    Paint result;
    if (auto it = rules_.find(f); it != rules_.end())
        for (const auto& [threshold, p] : it->second) {
            if (threshold > zoom)
                break;
            merge(result, p);
        }
    return result;
}
Theme Theme::preset(Palette palette) {
    using enum MapFeature;
    Theme theme;
    if (palette == Palette::TechForge)
        return theme;
    using Colors = std::array<std::uint32_t, 10>;
    // Background, land, vegetation, water, freeway, primary, secondary, local, buildings, labels.
    Colors colors;
    switch (palette) {
    case Palette::Night:
        colors = {0x071320, 0x162131, 0x122d29, 0x092644, 0xe8ac66,
                  0xaa8d77, 0x746e73, 0x494e5c, 0x313949, 0xd1dbe7};
        break;
    case Palette::Daylight:
        colors = {0xb9dbee, 0xf4f0e5, 0xc9dfb8, 0x9dcfe7, 0xdc752b,
                  0xd8a456, 0xb9ac93, 0xc9c4b9, 0xdcd5cb, 0x243447};
        break;
    case Palette::Tactical:
        colors = {0x091610, 0x1e3026, 0x254631, 0x102c34, 0xe8de79,
                  0xacc78b, 0x759271, 0x46654c, 0x394f40, 0xd7f5cd};
        break;
    case Palette::Minimal:
        colors = {0xe2e7ec, 0xf4f4f2, 0xe5ece3, 0xc5d7e2, 0x505861,
                  0x818991, 0xa3acb3, 0xc7cbd0, 0xe3e4e5, 0x353d44};
        for (auto f : {service, paths, rail, buildings})
            theme.set(f, {.visible = false});
        break;
    default:
        throw std::invalid_argument("Unknown palette");
    }
    unsigned i = 0;
    for (auto f : {background, land, vegetation, water, freeway, primary, secondary, residential,
                   buildings, labels})
        theme.set(f, {.rgb = colors[i++]});
    for (auto f : {service, paths})
        theme.set(f, {.rgb = colors[7]});
    return theme;
}
} // namespace earthforge
