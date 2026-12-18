#pragma once
#include <array>
#include <string_view>

namespace earthforge {
/** @brief Semantic map groups independent of the native style format. */
enum class MapFeature {
    background,  ///< Base canvas.
    land,        ///< Land use and ground fill.
    vegetation,  ///< Parks and land cover.
    water,       ///< Water bodies and coastlines.
    freeway,     ///< Motorways and trunk roads.
    primary,     ///< Primary roads.
    secondary,   ///< Secondary and tertiary roads.
    residential, ///< Local streets.
    service,     ///< Service roads.
    paths,       ///< Paths and tracks.
    rail,        ///< Rail lines.
    runways,     ///< Airport movement surfaces.
    boundaries,  ///< Administrative strokes.
    buildings,   ///< Footprints and extrusions.
    labels,      ///< Text and symbols.
    terrain,     ///< Terrain shading.
    count        ///< Number of groups and sentinel for unbound layers.
};
/** @brief Stable serialization and UI names in feature order. */
inline constexpr std::array<std::string_view, static_cast<unsigned>(MapFeature::count)>
    feature_names{"background", "land",        "vegetation", "water",  "freeway", "primary",
                  "secondary",  "residential", "service",    "paths",  "rail",    "runways",
                  "boundaries", "buildings",   "labels",     "terrain"};
} // namespace earthforge
