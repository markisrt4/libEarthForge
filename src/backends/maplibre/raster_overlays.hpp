#pragma once
#include "earthforge/interfaces/renderer_types.hpp"
#include <mbgl/style/layers/raster_layer.hpp>
#include <mbgl/style/sources/raster_source.hpp>
#include <mbgl/style/style.hpp>
#include <map>
#include <stdexcept>

namespace earthforge::detail {
/** @brief Reconcile raster requests without replacing the native style.
 * @param style Active native style.
 * @param requested Desired raster overlays.
 * @param applied Installed raster overlays.
 * @param additions Native source additions.
 * @param removals Native source removals.
 * @param paint_updates Native opacity updates.
 */
inline void reconcile_rasters(mbgl::style::Style& style,
                              const std::map<std::string, RasterOverlay>& requested,
                              std::map<std::string, RasterOverlay>& applied,
                              std::size_t& additions, std::size_t& removals,
                              std::size_t& paint_updates) {
    for (const auto& [key, raster] : requested) {
        const auto id = "earthforge-raster-" + key;
        if (!applied.contains(key) &&
            (style.getSource(id) || style.getLayer(id)))
            throw std::runtime_error("Raster identifier collision");
    }
    for (auto it = applied.begin(); it != applied.end();) {
        const auto next = requested.find(it->first);
        if (next != requested.end() && next->second.tile_url == it->second.tile_url &&
            next->second.maximum_zoom == it->second.maximum_zoom) {
            ++it;
            continue;
        }
        const auto id = "earthforge-raster-" + it->first;
        style.removeLayer(id);
        style.removeSource(id);
        it = applied.erase(it);
        ++removals;
    }
    // Insert in reverse key order before the first semantic overlay, preserving
    // the same deterministic stacking as the initial style document.
    std::optional<std::string> before;
    for (const auto* layer : style.getLayers()) {
        if (layer->getID().starts_with("earthforge-overlay-")) {
            before = layer->getID();
            break;
        }
    }
    for (auto it = requested.rbegin(); it != requested.rend(); ++it) {
        const auto& [key, raster] = *it;
        const auto id = "earthforge-raster-" + key;
        auto old = applied.find(key);
        if (old == applied.end()) {
            mbgl::Tileset tiles({raster.tile_url},
                                {0, static_cast<std::uint8_t>(raster.maximum_zoom)});
            auto source = std::make_unique<mbgl::style::RasterSource>(id, tiles, 256);
            auto layer = std::make_unique<mbgl::style::RasterLayer>(id, id);
            layer->setRasterOpacity(static_cast<float>(raster.opacity));
            style.addSource(std::move(source));
            try {
                style.addLayer(std::move(layer), before);
            } catch (...) {
                style.removeSource(id);
                throw;
            }
            ++additions;
        } else if (old->second.opacity != raster.opacity) {
            auto* layer = style.getLayer(id);
            if (!layer)
                throw std::runtime_error("Missing raster layer");
            static_cast<mbgl::style::RasterLayer*>(layer)->setRasterOpacity(
                static_cast<float>(raster.opacity));
            ++paint_updates;
        }
        applied.insert_or_assign(key, raster);
        before = id;
    }
}
} // namespace earthforge::detail
