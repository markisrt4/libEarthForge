#pragma once
#include "earthforge/interfaces/terrain_provider_if.hpp"
#include <string>

namespace earthforge {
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
} // namespace earthforge
