#pragma once
#include "earthforge/layers/theme.hpp"
#include <functional>
#include <mbgl/style/layers/background_layer.hpp>
#include <mbgl/style/layers/fill_extrusion_layer.hpp>
#include <mbgl/style/layers/fill_layer.hpp>
#include <mbgl/style/layers/line_layer.hpp>
#include <mbgl/style/layers/symbol_layer.hpp>
#include <mbgl/style/style.hpp>
#include <mbgl/util/color.hpp>
#include <vector>

namespace earthforge::runtime_style {
using enum MapFeature;
/** @brief Map a pack layer to its semantic group.
 * @param id Native layer identifier.
 * @param type MapLibre layer type.
 * @return Group or the count sentinel for an unbound layer.
 */
inline MapFeature classify(std::string_view id, std::string_view type) {
    if (id.starts_with("earthforge-overlay-"))
        return count;
    if (type == "symbol")
        return labels;
    if (type == "background")
        return background;
    if (id.starts_with("national-motorways") || id.starts_with("motorways"))
        return freeway;
    if (id.starts_with("primary-roads"))
        return primary;
    if (id.starts_with("secondary-roads"))
        return secondary;
    if (id.starts_with("residential-roads"))
        return residential;
    if (id.starts_with("service-roads"))
        return service;
    if (id == "paths")
        return paths;
    if (id == "railways")
        return rail;
    if (id == "aeroways")
        return runways;
    if (id == "landcover" || id == "parks")
        return vegetation;
    if (id == "landuse" || id == "reference-land")
        return land;
    if (id.starts_with("water") || id == "reference-lakes" || id == "reference-coastlines")
        return water;
    if (id.starts_with("boundary-") || id.ends_with("-boundaries") || id.ends_with("-boundary"))
        return boundaries;
    if (id.starts_with("buildings"))
        return buildings;
    if (id == "terrain" || id == "hillshade")
        return terrain;
    return count;
}

// Keep native expression-valued defaults intact. Bindings only live for one style generation.
/** @brief Retain native property defaults and setters for one style generation.
 */
class Bindings {
    /** @brief Apply the difference between previous and requested paint.
     */
    using Setter = std::function<void(const Paint&, const Paint&)>;
    /** @brief Native layers sharing one semantic feature.
     */
    struct Group {
        StyleSupport support;        ///< Channels exposed by member layers.
        Paint applied;               ///< Most recently applied overrides.
        std::vector<Setter> setters; ///< Callbacks borrowing the active layers.
    };
    std::array<Group, feature_names.size()> groups_{}; ///< Bindings indexed by semantic feature.

    /** @brief Capture native expressions for later restoration.
     * @tparam L Concrete layer type.
     * @tparam C Color property type.
     * @tparam O Opacity property type.
     * @param group Destination for setters.
     * @param layer Borrowed until style replacement.
     * @param color Original color expression.
     * @param opacity Original opacity expression.
     * @param set_color Native color mutator.
     * @param set_opacity Native opacity mutator.
     */
    template <class L, class C, class O>
    static void colors(Group& group, L* layer, C color, O opacity, void (L::*set_color)(const C&),
                       void (L::*set_opacity)(const O&)) {
        group.support.color = group.support.opacity = true;
        group.setters.emplace_back([=](const Paint& old, const Paint& p) {
            if (old.rgb != p.rgb) {
                const auto rgb = p.rgb.value_or(0);
                const mbgl::Color value((rgb >> 16) / 255.f, ((rgb >> 8) & 255) / 255.f,
                                        (rgb & 255) / 255.f, 1.f);
                (layer->*set_color)(p.rgb ? C(value) : color);
            }
            if (old.opacity != p.opacity)
                (layer->*set_opacity)(p.opacity ? O(static_cast<float>(*p.opacity)) : opacity);
        });
    }

  public:
    /** @brief Inspect bound properties.
     * @param f Semantic group.
     * @return Available channels or empty support.
     */
    StyleSupport support(MapFeature f) const noexcept {
        const auto i = static_cast<unsigned>(f);
        return i < groups_.size() ? groups_[i].support : StyleSupport{};
    }
    /** @brief Replace bindings and capture original layer properties.
     * @param layers Borrowed layers that must outlive these bindings.
     */
    void bind(const std::vector<mbgl::style::Layer*>& layers) {
        using namespace mbgl::style;
        groups_ = {};
        for (auto* layer : layers) {
            const std::string_view type = layer->getTypeInfo()->type;
            const auto f = classify(layer->getID(), type);
            if (f == count)
                continue;
            auto& group = groups_[static_cast<unsigned>(f)];
            group.support.visibility = true;
            const auto visibility = layer->getVisibility();
            group.setters.emplace_back([=](const Paint& old, const Paint& p) {
                if (old.visible != p.visible)
                    layer->setVisibility(!p.visible   ? visibility
                                         : *p.visible ? VisibilityType::Visible
                                                      : VisibilityType::None);
            });
            if (type == "line") {
                auto* l = static_cast<LineLayer*>(layer);
                colors(group, l, l->getLineColor(), l->getLineOpacity(), &LineLayer::setLineColor,
                       &LineLayer::setLineOpacity);
                const auto width = l->getLineWidth();
                group.support.width = true;
                group.setters.emplace_back([=](const Paint& old, const Paint& p) {
                    if (old.width_px != p.width_px)
                        l->setLineWidth(p.width_px
                                            ? PropertyValue<float>(static_cast<float>(*p.width_px))
                                            : width);
                });
            } else if (type == "fill") {
                auto* l = static_cast<FillLayer*>(layer);
                colors(group, l, l->getFillColor(), l->getFillOpacity(), &FillLayer::setFillColor,
                       &FillLayer::setFillOpacity);
            } else if (type == "fill-extrusion") {
                auto* l = static_cast<FillExtrusionLayer*>(layer);
                colors(group, l, l->getFillExtrusionColor(), l->getFillExtrusionOpacity(),
                       &FillExtrusionLayer::setFillExtrusionColor,
                       &FillExtrusionLayer::setFillExtrusionOpacity);
            } else if (type == "background") {
                auto* l = static_cast<BackgroundLayer*>(layer);
                colors(group, l, l->getBackgroundColor(), l->getBackgroundOpacity(),
                       &BackgroundLayer::setBackgroundColor,
                       &BackgroundLayer::setBackgroundOpacity);
            } else if (type == "symbol") {
                auto* l = static_cast<SymbolLayer*>(layer);
                colors(group, l, l->getTextColor(), l->getTextOpacity(), &SymbolLayer::setTextColor,
                       &SymbolLayer::setTextOpacity);
            }
        }
    }
    /** @brief Update only groups whose effective paint changed.
     * @param theme Requested overrides.
     * @param zoom Current display level.
     */
    void apply(const Theme& theme, double zoom) {
        for (unsigned i = 0; i < groups_.size(); ++i) {
            auto& group = groups_[i];
            if (group.setters.empty())
                continue;
            const auto p = theme.resolve(static_cast<MapFeature>(i), zoom);
            if (p == group.applied)
                continue;
            for (const auto& set : group.setters)
                set(group.applied, p);
            group.applied = p;
        }
    }
};
} // namespace earthforge::runtime_style
