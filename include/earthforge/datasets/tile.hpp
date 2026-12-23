#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <cstdint>
#include <string>

namespace earthforge {
/** @brief WGS84 extent from southwest to northeast. West greater than east crosses the seam. */
struct GeographicExtent {
    GeographicPoint southwest; ///< Inclusive western and southern limits.
    GeographicPoint northeast; ///< Inclusive eastern and northern limits.
    /** @brief Check a normalized position against both limits.
     * @param point WGS84 radians.
     * @return True for covered positions including either antimeridian representation.
     */
    bool contains(GeographicPoint point) const noexcept;
    /** @brief Test coverage of a 33 by 33 north-first terrain mesh without traversing every vertex.
     * @param mesh WGS84 sample extent in radians. Split crossing meshes at the seam first.
     * @return Whether any vertex lies in this coverage. Invalid meshes return false.
     */
    bool covers_terrain_sample(const GeographicExtent& mesh) const noexcept;
};
/** @brief Offline tile request using XYZ coordinates with north-origin rows. */
struct TileKey {
    std::uint32_t level; ///< Dimensionless zoom level.
    std::uint32_t x;     ///< Column from west.
    std::uint32_t y;     ///< Row from north.
};
/** @brief Owned tile with provenance for visible credits. */
template <class Content> struct Tile {
    std::string dataset_id;  ///< Catalog source key.
    std::string attribution; ///< Required source credit.
    GeographicExtent extent; ///< Geodetic coverage.
    Content content;         ///< Independent payload.
};
/** @brief WGS84 ellipsoid elevations in north-first row-major order. */
struct TerrainGrid {
    std::uint32_t columns;            ///< Samples per row.
    std::uint32_t rows;               ///< Number of rows.
    std::vector<double> elevations_m; ///< Finite heights at grid nodes.
};
/** @brief Top-down tightly packed sRGB imagery. */
struct Imagery {
    std::uint32_t width_px;         ///< Pixel columns.
    std::uint32_t height_px;        ///< Pixel rows.
    std::vector<std::uint8_t> rgba; ///< Straight-alpha RGBA8 pixels.
};
/** @brief Extruded footprint with WGS84 ellipsoid heights. */
struct Building {
    std::string id; ///< Source identity.
    Polyline ring;  ///< Closed longitude-first footprint.
    double base_m;  ///< Ellipsoidal base height.
    double roof_m;  ///< Ellipsoidal roof height.
};
} // namespace earthforge
