#pragma once
#include "earthforge/datasets/catalog.hpp"
#include <filesystem>
#include <string>

namespace earthforge {
/** @brief Offline ORC presentation or standalone EarthForge vector data. */
struct MapPack {
    std::filesystem::path boundaries; ///< Canonical directory of builder reference data.
    std::string style;                ///< Local MapLibre style (legacy overlays removed).
    std::filesystem::path regional;   ///< Canonical regional archive.
    std::filesystem::path national;   ///< Optional national archive, empty when absent.
    std::string regional_credit =
        "© OpenStreetMap contributors · ODbL"; ///< Regional source credit.
    std::vector<Dataset> assets{}; ///< Resolved vector artifact metadata; legacy fields retained.
};
/** @brief Open a trusted, immutable map-builder deployment without updating it.
 * @param root Trusted ORC root or validated EarthForge vector root.
 * @param shared For legacy packs, omit native road and building paint when supplied by shared
 * geometry.
 * @return Local style and boundaries, both empty for an unstyled standalone vector source.
 * @throws std::exception Missing assets, escaped paths or unsupported builder schema.
 */
MapPack open_map_pack(const std::filesystem::path& root, bool shared = false);
} // namespace earthforge
