#pragma once
#include "earthforge/backends/native.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include <filesystem>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge {
/** @brief Geographic asset configuration independent of native SDK types. */
struct AssetRendererOptions {
    std::filesystem::path root;           ///< Existing immutable geographic asset root.
    MapCamera initial_view{};             ///< Initial geographic camera in radians.
    MemoryProfile memory{};               ///< Globe resource budget.
    bool terrain = false;                 ///< Enable globe elevation packs.
    bool relative_terrain = false;        ///< Explicitly allow approximate visual relief.
    HeightConversion height_conversion{}; ///< Optional vertical datum conversion.
};

/** @brief Construct a MapLibre image renderer from an installed map pack.
 * Link EarthForge::MapLibre and EarthForge::GeoJSON.
 * @param options Asset root and initial camera.
 * @param credit Host attribution receiver.
 * @param image Host image receiver.
 * @return Renderer on the calling thread.
 */
inline std::unique_ptr<RendererIf> make_maplibre_assets(const AssetRendererOptions& options,
                                                        CreditSink credit, ImageSink image) {
    if (options.terrain || options.relative_terrain || options.height_conversion)
        throw std::invalid_argument("MapLibre asset renderer does not support globe terrain");
    auto pack = open_map_pack(options.root);
    auto renderer = make_maplibre(std::move(credit), std::move(image), std::move(pack.style));
    if (!renderer || !renderer->camera() || !renderer->camera()->set_view(options.initial_view))
        throw std::runtime_error("MapLibre initial camera rejected");
    return renderer;
}

/** @brief Construct an osgEarth renderer from installed geographic assets.
 * @param options Asset root and initial camera.
 * @param credit Host attribution receiver.
 * @param embedded Use the current host graphics context.
 * @return Renderer on the calling thread.
 */
inline std::unique_ptr<RendererIf> make_globe_assets(const AssetRendererOptions& options,
                                                     CreditSink credit, bool embedded = false) {
    constexpr double degrees = 180.0 / std::numbers::pi;
    const auto& view = options.initial_view;
    auto renderer = make_osgearth_assets(
        std::move(credit), options.root.string(), view.center.latitude_rad * degrees,
        view.center.longitude_rad * degrees, view.zoom_level, embedded, options.memory,
        options.terrain, options.height_conversion, 1.0, options.relative_terrain);
    if (!renderer || !renderer->camera() || !renderer->camera()->set_view(view))
        throw std::runtime_error("Globe initial camera rejected");
    return renderer;
}
} // namespace earthforge
