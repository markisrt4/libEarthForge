#pragma once
#include "earthforge/interfaces/renderer_if.hpp"

namespace earthforge {
/** @brief UI-independent layer selection. Native indices are scene-local. */
enum class LayerDomain { semantic, native };
struct LayerSelection {
    LayerDomain domain;
    unsigned index;
};
struct LayerPresentation {
    LayerSelection selection;
    std::string name;
    // Absent means the backend default is inherited or visibility is unknown.
    std::optional<bool> visible;
    bool toggleable;
};

/** @brief Read supported controls from existing renderer contracts, without caching state. */
inline std::vector<LayerPresentation> presentation_layers(const RendererIf& renderer,
                                                         double zoom) {
    std::vector<LayerPresentation> result;
    for (unsigned i = 0; i < feature_names.size(); ++i) {
        const auto feature = static_cast<MapFeature>(i);
        if (renderer.style_support(feature).visibility)
            result.push_back({{LayerDomain::semantic, i}, std::string(feature_names[i]),
                              renderer.theme().resolve(feature, zoom).visible, true});
    }
    for (const auto& layer : renderer.native_layers())
        result.push_back({{LayerDomain::native, layer.index}, layer.name,
                          layer.toggleable ? std::optional<bool>{layer.visible} : std::nullopt,
                          layer.toggleable});
    return result;
}

/** @brief Set explicit visibility, or restore inherited semantic visibility.
 * Native selections must be refreshed after scene changes.
 */
inline bool set_layer_visibility(RendererIf& renderer, LayerSelection selection,
                                 std::optional<bool> visible) {
    if (selection.domain == LayerDomain::native) {
        if (!visible) return false;
        for (const auto& layer : renderer.native_layers())
            if (layer.index == selection.index && layer.toggleable)
                return layer.visible == *visible || renderer.toggle_native_layer(layer.index);
        return false;
    }
    if (selection.index >= feature_names.size()) return false;
    const auto feature = static_cast<MapFeature>(selection.index);
    if (!renderer.style_support(feature).visibility) return false;
    auto theme = renderer.theme();
    theme.reset(feature, StyleProperty::visibility);
    if (visible)
        theme.set(feature, {.visible = *visible});
    // set_theme may report unrelated unsupported overrides; the requested
    // visibility channel has already been checked above.
    renderer.set_theme(std::move(theme));
    return true;
}
} // namespace earthforge
