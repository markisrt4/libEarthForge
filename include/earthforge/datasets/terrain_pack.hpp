#pragma once
#include "earthforge/interfaces/terrain_provider_if.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace earthforge {
/** @brief Convert a source datum, WGS84 point in radians and source metres to
 * WGS84 ellipsoid metres. Return null for an unsupported datum or missing coverage.
 */
using HeightConversion =
    std::function<std::optional<double>(std::string_view, GeographicPoint, double)>;

/** @brief Approximate visual relief only; not a vertical datum transformation.
 * @param datum Exact supported source datum description.
 * @param point Geographic sample location (unused for visual relief).
 * @param value Source elevation in metres.
 * @return Unshifted source elevation, or null for unsupported datum.
 */
inline std::optional<double> approximate_relief_height(std::string_view datum,
                                                       GeographicPoint point, double value) {
    (void)point;
    if (datum == "USGS 3DEP source datum unresolved; relative relief, not ellipsoid heights" ||
        datum == "North American Vertical Datum of 1988 (NAVD 88)")
        return value;
    return std::nullopt;
}

/** @brief Terrain pack source supporting native geographic pager extents. */
class TerrainPackProviderIf : public TerrainProviderIf {
  public:
    /** @brief Combined source attribution, empty when no packs exist. */
    virtual std::string source_attribution() const = 0;
    /** @brief Query already decoded terrain without disk access. */
    virtual std::optional<double> cached_height(GeographicPoint point, unsigned level) const = 0;
    /** @brief Sample a complete north-first 33 by 33 geographic grid.
     * @param extent Non-wrapping WGS84 extent in radians.
     * @param level Requested detail level.
     * @param stop Cooperative cancellation.
     * @return Attributed ellipsoid heights or null for incomplete coverage.
     */
    virtual std::optional<Tile<TerrainGrid>> load_extent(GeographicExtent extent, unsigned level,
                                                         std::stop_token stop = {}) = 0;
};

/** @brief Return WGS84 pack footprints in radians, or an empty list for unknown coverage.
 * @param provider Immutable terrain source.
 */
std::vector<GeographicExtent> terrain_pack_coverage(const TerrainPackProviderIf& provider);

/** @brief Read a trusted, previously validated ORC relief pack (schema 1–3).
 * @param directory Immutable pack containing manifest.json for the provider lifetime.
 * @param id Caller-assigned nonempty dataset identity.
 * @param convert Owned callback required for every datum except "WGS84 ellipsoid".
 * @return Synchronous provider of complete 33 by 33 north-first geographic grids
 * over XYZ extents. Incomplete coverage returns null. Serialize calls per instance.
 * @throws std::exception Missing or malformed pack metadata.
 */
std::unique_ptr<TerrainPackProviderIf> open_terrain_pack(const std::filesystem::path& directory,
                                                         std::string id,
                                                         HeightConversion convert = {});
/** @brief Discover published regional terrain mosaics beneath an installed asset root.
 * @param root Installed asset root.
 * @param convert Explicit source datum conversion.
 * @return Combined provider with a shared eight-grid cache.
 */
std::unique_ptr<TerrainPackProviderIf> discover_terrain(const std::filesystem::path& root,
                                                        HeightConversion convert = {});
} // namespace earthforge
