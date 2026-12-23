#pragma once
#include "earthforge/interfaces/renderer_if.hpp"
#include <algorithm>

namespace earthforge {
/** @brief UI-independent layer selection. Native indices are scene-local. */
enum class LayerDomain { semantic, native, exaggeration };

/** @brief Convert a window coordinate or delta to framebuffer units.
 * @param value Logical coordinate or delta.
 * @param logical Logical window dimension.
 * @param pixels Corresponding framebuffer dimension.
 * @return Scaled value, or unchanged value for a nonpositive logical dimension.
 */
inline double drawable_coordinate(double value, int logical, unsigned pixels) {
    return logical > 0 ? value * pixels / logical : value;
}

/** @brief Find a row inside the painted, half-open panel rectangle.
 * @param x Horizontal panel coordinate.
 * @param y Vertical panel coordinate.
 * @param width Panel width.
 * @param rows Number of rows.
 * @param height Positive row height in the same units as the coordinates.
 * @return Zero-based row index, or empty outside the panel.
 */
inline std::optional<unsigned> panel_row(double x, double y, int width, int rows, int height) {
    if (!(x >= 0 && x < width && y >= 0 && y < rows * height))
        return {};
    return static_cast<unsigned>(y / height);
}
/// Identity of a semantic or native layer.
struct LayerSelection {
    /// Layer identity domain.
    LayerDomain domain;
    /// Index within the selected domain.
    unsigned index;
};
/// Backend-independent layer presentation state.
struct LayerPresentation {
    /// Layer identity.
    LayerSelection selection;
    /// Human-readable layer name.
    std::string name;
    // Absent means the backend default is inherited or visibility is unknown.
    /// Visibility state, absent when inherited or unknown.
    std::optional<bool> visible;
    /// Whether visibility can be changed.
    bool toggleable;
};

/** @brief Read supported controls from existing renderer contracts, without caching state.
 * @param renderer Borrowed renderer.
 * @param zoom Current map level.
 * @return Available layer presentation states.
 */
inline std::vector<LayerPresentation> presentation_layers(const RendererIf& renderer, double zoom) {
    std::vector<LayerPresentation> result;
    for (unsigned i = 0; i < feature_names.size(); ++i) {
        const auto feature = static_cast<MapFeature>(i);
        if (renderer.style_support(feature).visibility)
            result.push_back({{LayerDomain::semantic, i},
                              std::string(feature_names[i]),
                              renderer.theme().resolve(feature, zoom).visible,
                              true});
    }
    for (const auto& layer : renderer.native_layers())
        result.push_back({{LayerDomain::native, layer.index},
                          layer.name,
                          layer.toggleable ? std::optional<bool>{layer.visible} : std::nullopt,
                          layer.toggleable});
    return result;
}

/** @brief Set explicit visibility, or restore inherited semantic visibility.
 * Native selections must be refreshed after scene changes.
 * @param renderer Borrowed renderer.
 * @param selection Target layer identity.
 * @param visible Explicit visibility or inherited default.
 * @return Whether the request was accepted.
 */
inline bool set_layer_visibility(RendererIf& renderer, LayerSelection selection,
                                 std::optional<bool> visible) {
    if (selection.domain == LayerDomain::exaggeration)
        return false;
    if (selection.domain == LayerDomain::native) {
        if (!visible)
            return false;
        for (const auto& layer : renderer.native_layers())
            if (layer.index == selection.index && layer.toggleable)
                return layer.visible == *visible || renderer.toggle_native_layer(layer.index);
        return false;
    }
    if (selection.index >= feature_names.size())
        return false;
    const auto feature = static_cast<MapFeature>(selection.index);
    if (!renderer.style_support(feature).visibility)
        return false;
    auto theme = renderer.theme();
    theme.reset(feature, StyleProperty::visibility);
    if (visible)
        theme.set(feature, {.visible = *visible});
    // set_theme may report unrelated unsupported overrides; the requested
    // visibility channel has already been checked above.
    renderer.set_theme(std::move(theme));
    return true;
}
/** @brief An explicit layer command, with no dependency on widget state. */
/// Explicit layer command.
struct LayerAction {
    /// Target layer identity.
    LayerSelection selection;
    /// Requested visibility or inherited default.
    std::optional<bool> visible;
    /// Human-readable action label.
    std::string label;
};

/** @brief Generate actions from a fresh presentation snapshot.
 * @param renderer Borrowed renderer.
 * @param zoom Current map level.
 * @return Supported layer commands.
 */
inline std::vector<LayerAction> layer_actions(const RendererIf& renderer, double zoom) {
    std::vector<LayerAction> result;
    const auto state = renderer.terrain_presentation();
    if (state.exaggeration && state.minimum_exaggeration && state.maximum_exaggeration) {
        for (unsigned scale : {1u, 2u, 5u, 10u}) {
            if (scale >= *state.minimum_exaggeration && scale <= *state.maximum_exaggeration)
                result.push_back({{LayerDomain::exaggeration, scale},
                                  scale == *state.exaggeration,
                                  "Relief  " + std::to_string(scale) + "x"});
        }
    }
    auto layers = presentation_layers(renderer, zoom);
    std::stable_partition(layers.begin(), layers.end(), [](const auto& layer) {
        return layer.selection.domain == LayerDomain::native;
    });
    for (const auto& layer : layers) {
        if (!layer.toggleable)
            continue;
        const std::string name =
            (layer.selection.domain == LayerDomain::native ? "Scene: " : "Map: ") + layer.name;
        if (!layer.visible || !*layer.visible)
            result.push_back({layer.selection, true, "Show " + name});
        if (!layer.visible || *layer.visible)
            result.push_back({layer.selection, false, "Hide " + name});
        if (layer.selection.domain == LayerDomain::semantic && layer.visible)
            result.push_back({layer.selection, std::nullopt, "Default " + name});
    }
    return result;
}

/** @brief Dispatch an explicit action; refresh native selections after scene changes.
 * @param renderer Borrowed renderer.
 * @param action Requested layer command.
 * @return Whether the request was accepted.
 */
inline bool apply_layer_action(RendererIf& renderer, const LayerAction& action) {
    if (action.selection.domain == LayerDomain::exaggeration)
        return renderer.set_terrain_exaggeration(action.selection.index);
    return set_layer_visibility(renderer, action.selection, action.visible);
}
} // namespace earthforge
