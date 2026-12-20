#pragma once
#include "earthforge/interfaces/terrain_provider_if.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>

namespace earthforge {
/** @brief Convert a source datum, WGS84 point in radians and source metres to
 * WGS84 ellipsoid metres. Return null for an unsupported datum or missing coverage.
 */
using HeightConversion =
    std::function<std::optional<double>(std::string_view, GeographicPoint, double)>;

/** @brief Read a trusted, previously validated ORC relief pack (schema 1–3).
 * @param directory Immutable pack containing manifest.json for the provider lifetime.
 * @param id Caller-assigned nonempty dataset identity.
 * @param convert Owned callback required for every datum except "WGS84 ellipsoid".
 * @return Synchronous provider of complete 33 by 33 north-first geographic grids
 * over XYZ extents. Incomplete coverage returns null. Serialize calls per instance.
 * @throws std::exception Missing or malformed pack metadata.
 */
std::unique_ptr<TerrainProviderIf> open_terrain_pack(const std::filesystem::path& directory,
                                                     std::string id, HeightConversion convert = {});
} // namespace earthforge
