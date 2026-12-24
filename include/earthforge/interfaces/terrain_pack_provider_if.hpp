#pragma once
#include "earthforge/interfaces/terrain_provider_if.hpp"
#include <string>
#include <utility>
#include <vector>

namespace earthforge {
/** @brief North-first samples and validity mask; invalid elevations are unspecified. */
struct PartialTerrainGrid {
    TerrainGrid grid;
    std::vector<bool> valid;
};
/** @brief Terrain pack source supporting native geographic pager extents. */
class TerrainPackProviderIf : public TerrainProviderIf {
  public:
    /** @brief Inspect source attribution.
     * @return Combined credits, empty when no packs exist.
     */
    virtual std::string source_attribution() const = 0;
    /** @brief Query already decoded terrain without disk access.
     * @param point WGS84 geographic location in radians.
     * @param level Requested detail level.
     * @return Cached ellipsoid height in metres, or empty if unavailable.
     */
    virtual std::optional<double> cached_height(GeographicPoint point, unsigned level) const = 0;
    /** @brief Sample a complete north-first 33 by 33 geographic grid.
     * @param extent Non-wrapping WGS84 extent in radians.
     * @param level Requested detail level.
     * @param stop Cooperative cancellation.
     * @return Attributed ellipsoid heights or null for incomplete coverage.
     */
    virtual std::optional<Tile<TerrainGrid>> load_extent(GeographicExtent extent, unsigned level,
                                                         std::stop_token stop = {}) = 0;
    /** @brief Return available samples, or null if none or cancelled. */
    virtual std::optional<Tile<PartialTerrainGrid>> load_partial_extent(
        GeographicExtent extent, unsigned level, std::stop_token stop = {}) {
        auto tile = load_extent(extent, level, stop);
        if (!tile || stop.stop_requested())
            return {};
        std::vector<bool> valid(tile->content.elevations_m.size(), true);
        return Tile<PartialTerrainGrid>{std::move(tile->dataset_id), std::move(tile->attribution),
                                        extent, {std::move(tile->content), std::move(valid)}};
    }
};
} // namespace earthforge
