#pragma once
#include "earthforge/datasets/tile.hpp"
#include "earthforge/geography/map_feature.hpp"
#include "earthforge/interfaces/boundary_provider_if.hpp"
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace earthforge {
/** @brief Cartographic metadata for one road fragment. Original source tags remain available. */
struct RoadFeature {
    MapFeature classification = MapFeature::residential; ///< Semantic road style.
    std::string reference;                               ///< Route designation.
    std::string surface;                                 ///< Surface material.
    bool bridge = false;                                 ///< Elevated bridge segment.
    bool tunnel = false;                                 ///< Underground tunnel segment.
    int layer = 0;                                       ///< Relative stacking order.
};
/** @brief Political stroke with optional jurisdiction identifiers. */
struct PoliticalFeature {
    BoundaryKind kind = BoundaryKind::country; ///< Presentation category.
    bool emphasized = false;                   ///< Source highlight.
    std::string left;                          ///< Jurisdiction to the left of the stroke.
    std::string right;                         ///< Jurisdiction to the right of the stroke.
    bool area = false; ///< Query-only jurisdiction polygon alongside deduplicated display strokes.
    std::optional<unsigned> admin_level; ///< Source administrative hierarchy.
};
/** @brief Origin of the vertical span. Unknown heights are never extruded. */
enum class HeightSource {
    unknown,  ///< No usable height.
    reported, ///< Explicit height from the source.
    estimated ///< Height inferred from source metadata.
};
/** @brief One outer footprint followed by zero or more inner rings. */
struct BuildingFeature {
    std::optional<double> height_m;    ///< Roof above local ground, in metres.
    double minimum_height_m = 0;       ///< Bottom above local ground, in metres.
    std::optional<double> elevation_m; ///< Ground height above WGS84 ellipsoid, when known.
    HeightSource source = HeightSource::unknown; ///< Provenance of height.
    std::optional<unsigned> levels;              ///< Explicit storey count.
    std::string roof_shape;                      ///< Source roof description.
    std::string material;                        ///< Source construction material.
};
/** @brief Extensible point or line category using an existing semantic paint group. */
struct CustomFeature {
    std::string category;                 ///< Application-defined key.
    MapFeature style = MapFeature::paths; ///< Paint group.
};
/** @brief One queryable WGS84 geometry in longitude-first radians. */
struct GeographicFeature {
    std::string id;   ///< Unique fragment key within the tile.
    std::string name; ///< Optional display name.
    std::variant<RoadFeature, PoliticalFeature, BuildingFeature, CustomFeature>
        data;                                      ///< Typed metadata.
    std::vector<Polyline> paths;                   ///< Independent lines, points or building rings.
    std::map<std::string, std::string> attributes; ///< Original source tags.
    double minimum_zoom = 0;                       ///< First visible zoom, inclusive.
    double maximum_zoom = 33;                      ///< Upper zoom cutoff, exclusive.
    /** @brief Resolve presentation category. @return Semantic style key. */
    MapFeature style() const noexcept;
};
/** @brief Attributed fragment collection shared by multiple views. */
using FeatureTile = Tile<std::vector<GeographicFeature>>;
/** @brief Shared immutable tile lease, valid after cache eviction. */
using FeatureLease = std::shared_ptr<const FeatureTile>;
/** @brief Validate content and acquire immutable ownership.
 * @param tile Attributed geometry. @return Shareable lease. @throws std::invalid_argument Invalid
 * data.
 */
FeatureLease retain(FeatureTile tile);
/** @brief Adapt existing deduplicated boundary lines.
 * @param snapshot Validated administrative groups. @return Attributed feature collection.
 */
FeatureLease retain_boundaries(const BoundarySnapshot& snapshot);
/** @brief Convert absolute ellipsoid building spans without guessing terrain.
 * @param tile Existing provider payload. @return Attributed footprint collection.
 */
FeatureLease retain_buildings(Tile<std::vector<Building>> tile);
/** @brief XYZ tile coverage. @param key North-origin tile through zoom 30. @return WGS84 bounds. */
GeographicExtent tile_extent(TileKey key);
/** @brief Return a bounded XYZ neighbourhood, wrapping longitude and clipping poles.
 * @param center WGS84 target. @param level Tile zoom. @param radius Neighbour tile count per side.
 * @return Unique keys, center first.
 */
std::vector<TileKey> neighbourhood(GeographicPoint center, unsigned level, unsigned radius);
/** @brief Immutable snapshot with a latitude-sorted feature bounds index. */
class Geography {
  public:
    /** @brief Owned query result retaining source provenance. */
    struct Match {
        FeatureLease tile; ///< Retained payload.
        std::size_t index; ///< Feature index.
        /** @brief Access geometry. @return Feature valid for lease lifetime. */
        const GeographicFeature& feature() const { return tile->content.at(index); }
    };
    /** @brief Distance to the nearest part of a retained feature. */
    struct Hit : Match {
        double distance_m; ///< Surface distance in metres.
    };
    /** @brief Search loaded geometry regardless of display visibility. */
    struct Nearby {
        GeographicPoint center; ///< WGS84 longitude and latitude in radians.
        double radius_m;        ///< Inclusive finite nonnegative radius in metres.
        std::size_t limit = 50; ///< Maximum unique results.
        std::optional<std::string> category = {}; ///< Exact semantic category or source class.
        std::optional<std::string> name = {};     ///< ASCII case-insensitive substring.
    };
    /** @brief Rank retained geometry by spherical distance.
     * @param search Independent spatial and metadata constraints.
     * @return Nearest fragment per dataset and source identity, closest first.
     * @throws std::invalid_argument Invalid center or radius.
     */
    std::vector<Hit> nearby(const Nearby& search) const;
    /** @brief Index retained tiles. @param tiles Validated leases shared among views. */
    explicit Geography(std::vector<FeatureLease> tiles);
    /** @brief Query intersecting feature envelopes, including antimeridian crossings.
     * @param bounds WGS84 window. @param zoom Display zoom. @param filter Optional semantic group.
     * @return Owned candidate leases.
     */
    std::vector<Match> query(GeographicExtent bounds, double zoom,
                             std::optional<MapFeature> filter = {}) const;
    /** @brief Query a spherical search envelope, including polar caps.
     * @param center WGS84 target. @param radius_m Search radius in metres. @param zoom Display
     * zoom.
     * @return Candidates for application-specific exact distance checks.
     */
    std::vector<Match> nearby(GeographicPoint center, double radius_m, double zoom) const;
    /** @brief Find containing buildings and administrative polygons using even-odd rings.
     * @param point WGS84 point. @param zoom Display zoom. @return Covering polygons including
     * edges.
     */
    std::vector<Match> containing(GeographicPoint point, double zoom) const;
    /** @brief Inspect geometry. @return Borrowed immutable tile list. */
    const auto& tiles() const { return tiles_; }
    /** @brief Inspect provenance. @return Deduplicated display credits. */
    const std::string& credit() const { return credit_; }

  private:
    /** @brief Test even-odd area coverage. @param f Geometry. @param point WGS84 radians. @return
     * Coverage including edges. */
    static bool covers(const GeographicFeature& f, GeographicPoint point);
    /** @brief Feature envelope sorted by southern latitude. */
    struct Entry {
        GeographicExtent bounds; ///< WGS84 window in radians, possibly crossing the date line.
        std::size_t tile;        ///< Lease slot.
        std::size_t index;       ///< Offset in the leased feature collection.
    };
    std::vector<FeatureLease> tiles_; ///< Leases keeping indexed features alive.
    std::vector<Entry> index_;        ///< Envelopes ordered by their southern edge.
    std::vector<double>
        north_;          ///< Prefix maxima of northern latitudes in radians for query pruning.
    std::string credit_; ///< Distinct credits in first-seen order.
};
} // namespace earthforge
