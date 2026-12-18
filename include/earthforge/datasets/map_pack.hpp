#pragma once
#include <filesystem>
#include <string>

namespace earthforge {
/** @brief Relocated offline presentation from an ORC schema-2 build. */
struct MapPack {
    std::filesystem::path boundaries; ///< Canonical directory of builder reference data.
    std::string style; ///< Local MapLibre style with EarthForge overlay layers removed.
    std::filesystem::path regional; ///< Canonical regional archive.
    std::filesystem::path national; ///< Optional national archive, empty when absent.
};
/** @brief Open a trusted, immutable map-builder deployment without updating it.
 * @param root Directory containing build-manifest.json and maps.
 * @param shared Omit native road and building paint when supplied by shared geometry.
 * @return Local style and shared administrative boundaries.
 * @throws std::exception Missing assets, escaped paths or unsupported builder schema.
 */
MapPack open_map_pack(const std::filesystem::path& root, bool shared = false);
} // namespace earthforge
