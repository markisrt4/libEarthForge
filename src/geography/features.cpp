#include "earthforge/geography/feature_model.hpp"
#include <mathforge/core/angles.hpp>
#include <mathforge/geodesy/mercator.hpp>
#include "earthforge/layers/boundary_layer.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <stdexcept>

namespace earthforge {
namespace {
constexpr double pi = std::numbers::pi;
constexpr GeographicExtent world{{-pi, -pi / 2}, {pi, pi / 2}};
/** @brief Reject invalid coordinates or inverted latitudes.
 * @param e WGS84 window in radians.
 */
void check(GeographicExtent e) {
    if (!valid_point(e.southwest) || !valid_point(e.northeast) ||
        e.southwest.latitude_rad > e.northeast.latitude_rad)
        throw std::invalid_argument("Invalid extent");
}
/** @brief Bound every path, allowing wrapped longitude.
 * @param f Validated geometry.
 * @return WGS84 extent in radians.
 */
GeographicExtent envelope(const GeographicFeature& f) {
    double west = pi, east = -pi, south = pi / 2, north = -pi / 2, positive = pi, negative = -pi;
    for (const auto& path : f.paths)
        for (auto [x, y] : path) {
            west = std::min(west, x);
            east = std::max(east, x);
            if (x >= 0)
                positive = std::min(positive, x);
            else
                negative = std::max(negative, x);
            south = std::min(south, y);
            north = std::max(north, y);
        }
    if (east - west > pi && positive - negative > pi)
        return {{positive, south}, {negative, north}};
    return {{west, south}, {east, north}};
}
/** @brief Test inclusive overlap across the date line.
 * @param a First WGS84 window.
 * @param b Second WGS84 window.
 * @return Whether the windows share a point.
 */
bool intersects(GeographicExtent a, GeographicExtent b) {
    const double y = std::max(a.southwest.latitude_rad, b.southwest.latitude_rad);
    return y <= std::min(a.northeast.latitude_rad, b.northeast.latitude_rad) &&
           (a.contains({b.southwest.longitude_rad, y}) ||
            b.contains({a.southwest.longitude_rad, y}));
}
} // namespace
MapFeature GeographicFeature::style() const noexcept {
    if (auto r = std::get_if<RoadFeature>(&data))
        return r->classification;
    if (auto c = std::get_if<CustomFeature>(&data))
        return c->style;
    return std::holds_alternative<BuildingFeature>(data) ? MapFeature::buildings
                                                         : MapFeature::boundaries;
}
/** @brief Check provenance, geometry and metadata before indexing.
 * @param tile Candidate payload.
 * @throws std::invalid_argument Invalid feature or tile.
 */
static void validate_tile(const FeatureTile& tile) {
    check(tile.extent);
    if (tile.dataset_id.empty() ||
        tile.attribution.find_first_not_of(" \t\r\n") == std::string::npos)
        throw std::invalid_argument("Missing feature provenance");
    std::set<std::string_view> ids;
    for (const auto& f : tile.content) {
        if (f.id.empty() || !ids.insert(f.id).second || f.paths.empty() ||
            !(0 <= f.minimum_zoom && f.minimum_zoom < f.maximum_zoom && f.maximum_zoom <= 33) ||
            static_cast<unsigned>(f.style()) >= feature_names.size())
            throw std::invalid_argument("Invalid feature identity or range");
        if (auto r = std::get_if<RoadFeature>(&f.data);
            r && (r->classification < MapFeature::freeway || r->classification > MapFeature::paths))
            throw std::invalid_argument("Invalid road class");
        if (auto p = std::get_if<PoliticalFeature>(&f.data);
            p && (p->kind < BoundaryKind::country || p->kind > BoundaryKind::disputed))
            throw std::invalid_argument("Invalid boundary kind");
        if (auto c = std::get_if<CustomFeature>(&f.data); c && c->category.empty())
            throw std::invalid_argument("Empty custom category");
        const auto* b = std::get_if<BuildingFeature>(&f.data);
        if (b && (b->source < HeightSource::unknown || b->source > HeightSource::estimated ||
                  !(b->minimum_height_m >= 0) || !std::isfinite(b->minimum_height_m) ||
                  (b->elevation_m && !std::isfinite(*b->elevation_m)) ||
                  (b->height_m &&
                   (!std::isfinite(*b->height_m) || *b->height_m <= b->minimum_height_m)) ||
                  b->height_m.has_value() != (b->source != HeightSource::unknown)))
            throw std::invalid_argument("Invalid building span");
        const auto* political = std::get_if<PoliticalFeature>(&f.data);
        const bool polygon = b || (political && political->area);
        for (const auto& p : f.paths)
            if (p.empty() || (p.size() < 2 && !std::holds_alternative<CustomFeature>(f.data)) ||
                (polygon && (p.size() < 4 || p.front() != p.back())) ||
                !std::all_of(p.begin(), p.end(), valid_point))
                throw std::invalid_argument("Invalid feature geometry");
    }
}
FeatureLease retain(FeatureTile tile) {
    validate_tile(tile);
    return std::make_shared<const FeatureTile>(std::move(tile));
}
FeatureLease retain_boundaries(const BoundarySnapshot& snapshot) {
    validate_boundary_snapshot(snapshot);
    FeatureTile tile{"political", snapshot.attribution, world, {}};
    for (const auto& r : snapshot.regions)
        for (const auto& path : r.paths) {
            GeographicFeature f;
            f.id = std::to_string(tile.content.size());
            f.name = r.name;
            PoliticalFeature p;
            p.kind = r.kind;
            p.emphasized = r.emphasized;
            f.data = p;
            f.paths = {path};
            tile.content.push_back(std::move(f));
        }
    return retain(std::move(tile));
}
FeatureLease retain_buildings(Tile<std::vector<Building>> tile) {
    FeatureTile result{tile.dataset_id, tile.attribution, tile.extent, {}};
    for (auto& b : tile.content) {
        GeographicFeature f;
        f.id = std::move(b.id);
        f.paths.push_back(std::move(b.ring));
        BuildingFeature metadata;
        metadata.elevation_m = b.base_m;
        metadata.height_m = b.roof_m - b.base_m;
        metadata.source = HeightSource::reported;
        f.data = metadata;
        result.content.push_back(std::move(f));
    }
    return retain(std::move(result));
}
GeographicExtent tile_extent(TileKey key) {
    if (key.level > 30 || key.x >= (1u << key.level) || key.y >= (1u << key.level))
        throw std::invalid_argument("Invalid XYZ tile");
    const double n = 1u << key.level;
    auto point = [n](unsigned x, unsigned y) {
        const auto p = mathforge::inverse_normalized_mercator({x / n, y / n});
        return GeographicPoint{p.longitude_rad, p.latitude_rad};
    };
    return {point(key.x, key.y + 1), point(key.x + 1, key.y)};
}
std::vector<TileKey> neighbourhood(GeographicPoint p, unsigned level, unsigned radius) {
    if (level > 30 || radius > 16 || !valid_point(p))
        throw std::invalid_argument("Invalid tile request");
    const int n = 1 << level;
    const int x = int((p.longitude_rad / pi + 1) * 0.5 * n) % n;
    // Preserve legacy rounding at the Web Mercator cutoff and exact tile edges.
    const double mercator = std::abs(p.latitude_rad) == pi / 2
                                ? std::copysign(pi, p.latitude_rad)
                                : std::clamp(mathforge::mercator_ordinate(p.latitude_rad), -pi, pi);
    const int y = std::clamp(int((1 - mercator / pi) * 0.5 * n), 0, n - 1);
    std::vector<TileKey> keys;
    std::set<std::pair<int, int>> seen;
    for (int r = 0; r <= int(radius); ++r)
        for (int j = -r; j <= r; ++j)
            for (int i = -r; i <= r; ++i) {
                if (std::max(std::abs(i), std::abs(j)) != r)
                    continue;
                const int col = ((x + i) % n + n) % n;
                if (y + j >= 0 && y + j < n && seen.emplace(col, y + j).second)
                    keys.push_back({level, unsigned(col), unsigned(y + j)});
            }
    return keys;
}
Geography::Geography(std::vector<FeatureLease> tiles) : tiles_(std::move(tiles)) {
    std::set<std::string> credits;
    for (std::size_t t = 0; t < tiles_.size(); ++t) {
        if (!tiles_[t])
            throw std::invalid_argument("Null geography lease");
        const auto& tile = *tiles_[t];
        validate_tile(tile);
        if (credits.insert(tile.attribution).second) {
            if (!credit_.empty())
                credit_ += " · ";
            credit_ += tile.attribution;
        }
        for (std::size_t i = 0; i < tile.content.size(); ++i)
            index_.push_back({envelope(tile.content[i]), t, i});
    }
    std::sort(index_.begin(), index_.end(), [](const auto& a, const auto& b) {
        return a.bounds.southwest.latitude_rad < b.bounds.southwest.latitude_rad;
    });
    for (const auto& e : index_)
        north_.push_back(
            std::max(north_.empty() ? -pi / 2 : north_.back(), e.bounds.northeast.latitude_rad));
}
std::vector<Geography::Match> Geography::query(GeographicExtent bounds, double zoom,
                                               std::optional<MapFeature> filter) const {
    check(bounds);
    if (!std::isfinite(zoom))
        throw std::invalid_argument("Invalid feature zoom");
    std::vector<Match> result;
    const auto begin =
        std::lower_bound(north_.begin(), north_.end(), bounds.southwest.latitude_rad);
    for (auto it = index_.begin() + (begin - north_.begin()); it != index_.end(); ++it) {
        const auto& entry = *it;
        if (entry.bounds.southwest.latitude_rad > bounds.northeast.latitude_rad)
            break;
        if (!intersects(bounds, entry.bounds))
            continue;
        const auto& f = tiles_[entry.tile]->content[entry.index];
        if (zoom >= f.minimum_zoom && zoom < f.maximum_zoom && (!filter || f.style() == *filter))
            result.push_back({tiles_[entry.tile], entry.index});
    }
    return result;
}
std::vector<Geography::Match> Geography::nearby(GeographicPoint p, double radius_m,
                                                double zoom) const {
    if (!valid_point(p) || !std::isfinite(radius_m) || radius_m < 0)
        throw std::invalid_argument("Invalid search");
    const double d = radius_m / 6371008.8;
    GeographicExtent e = world;
    e.southwest.latitude_rad = std::max(-pi / 2, p.latitude_rad - d);
    e.northeast.latitude_rad = std::min(pi / 2, p.latitude_rad + d);
    if (std::abs(p.latitude_rad) + d < pi / 2) {
        const double dx = std::asin(std::min(1., std::sin(d) / std::cos(p.latitude_rad)));
        e.southwest.longitude_rad = mathforge::remainder_angle(p.longitude_rad - dx);
        e.northeast.longitude_rad = mathforge::remainder_angle(p.longitude_rad + dx);
    }
    return query(e, zoom);
}
std::vector<Geography::Match> Geography::containing(GeographicPoint point, double zoom) const {
    auto result = query({point, point}, zoom);
    std::erase_if(result, [point](const Match& m) { return !covers(m.feature(), point); });
    return result;
}
bool Geography::covers(const GeographicFeature& f, GeographicPoint point) {
    const auto* political = std::get_if<PoliticalFeature>(&f.data);
    if (!(political && political->area) && !std::holds_alternative<BuildingFeature>(f.data))
        return false;
    bool inside = false;
    for (const auto& ring : f.paths) {
        double ax = mathforge::remainder_angle(ring.front().longitude_rad - point.longitude_rad);
        double ay = ring.front().latitude_rad - point.latitude_rad;
        for (std::size_t i = 1; i < ring.size(); ++i) {
            const double bx =
                ax + mathforge::remainder_angle(ring[i].longitude_rad - ring[i - 1].longitude_rad);
            const double by = ring[i].latitude_rad - point.latitude_rad;
            if (ax * by == bx * ay && ax * bx <= 0 && ay * by <= 0)
                return true;
            if ((ay > 0) != (by > 0) && ax - ay * (bx - ax) / (by - ay) > 0)
                inside = !inside;
            ax = bx;
            ay = by;
        }
    }
    return inside;
}
} // namespace earthforge
