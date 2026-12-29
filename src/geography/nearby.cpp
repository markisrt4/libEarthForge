#include "earthforge/geography/feature_model.hpp"
#include <mathforge/core/angles.hpp>
#include <algorithm>
#include <cmath>
#include <mathforge/geodesy/earth_model.hpp>
#include <numbers>
#include <stdexcept>
#include <tuple>

namespace earthforge {
namespace {
constexpr double radius_m = mathforge::mean_earth.radius_m;
constexpr double pi = std::numbers::pi;

// Unit sphere with the query at (1,0,0). Rotating before projection keeps
// small longitude differences precise, including across the antimeridian.
struct Direction {
    double x, y, z;
};
Direction relative(GeographicPoint p, GeographicPoint origin) {
    const double lon = mathforge::remainder_angle(p.longitude_rad - origin.longitude_rad);
    const double lat = p.latitude_rad - origin.latitude_rad;
    const double c = std::abs(p.latitude_rad) == pi / 2 ? 0 : std::cos(p.latitude_rad);
    const double half = std::sin(lon / 2);
    const double shift = 2 * c * half * half;
    return {std::cos(lat) - shift * std::cos(origin.latitude_rad), c * std::sin(lon),
            std::sin(lat) + shift * std::sin(origin.latitude_rad)};
}
double distance_rad(const GeographicFeature& feature, GeographicPoint origin) {
    double best = pi;
    for (const auto& path : feature.paths) {
        Direction a{};
        for (const auto p : path) {
            const auto b = relative(p, origin);
            best = std::min(best, std::atan2(std::hypot(b.y, b.z), b.x));
            // The perpendicular foot lies on the minor arc only when both
            // endpoint tangents point toward the query. Degenerate arcs
            // contribute only the endpoint distances above.
            const Direction n{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
            if (n.y * a.z > n.z * a.y && b.y * n.z > b.z * n.y)
                best = std::min(best, std::atan2(std::abs(n.x), std::hypot(n.y, n.z)));
            a = b;
        }
    }
    return best;
}
char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
bool matches(const GeographicFeature& f, const Geography::Nearby& search) {
    if (search.name && !search.name->empty() &&
        std::search(f.name.begin(), f.name.end(), search.name->begin(), search.name->end(),
                    [](char a, char b) { return fold(a) == fold(b); }) == f.name.end())
        return false;
    if (!search.category)
        return true;
    const auto& category = *search.category;
    if (const auto* custom = std::get_if<CustomFeature>(&f.data)) {
        if (custom->category == category)
            return true;
    } else if (feature_names[static_cast<unsigned>(f.style())] == category)
        return true;
    const auto it = f.attributes.find("class");
    return it != f.attributes.end() && it->second == category;
}
auto identity(const Geography::Hit& hit) {
    const auto& f = hit.feature();
    const auto layer = f.attributes.find("mvt_layer");
    const auto id = f.attributes.find("mvt_id");
    const bool native = layer != f.attributes.end() && id != f.attributes.end();
    return std::tuple<std::string_view, std::string_view, std::string_view>{
        hit.tile->dataset_id, native ? std::string_view(layer->second) : std::string_view{},
        native ? id->second : f.id};
}
bool nearer(const Geography::Hit& a, const Geography::Hit& b) {
    if (a.distance_m != b.distance_m)
        return a.distance_m < b.distance_m;
    if (identity(a) != identity(b))
        return identity(a) < identity(b);
    return a.feature().id < b.feature().id;
}
} // namespace

std::vector<Geography::Hit> Geography::nearby(const Nearby& search) const {
    if (!valid_point(search.center) || !std::isfinite(search.radius_m) || search.radius_m < 0)
        throw std::invalid_argument("Invalid search");
    std::vector<Hit> hits;
    if (!search.limit)
        return hits;
    // Vertex envelopes can exclude the latitude extrema of great-circle arcs.
    // Scan retained entries and keep only the best K unique identities.
    for (const auto& entry : index_) {
        Hit hit{{tiles_[entry.tile], entry.index}, 0};
        const auto& f = hit.feature();
        if (!matches(f, search))
            continue;
        if (!covers(f, search.center))
            hit.distance_m = radius_m * distance_rad(f, search.center);
        if (hit.distance_m > search.radius_m ||
            (hits.size() == search.limit && !nearer(hit, hits.back())))
            continue;
        const auto duplicate = std::find_if(hits.begin(), hits.end(), [&](const Hit& old) {
            return identity(old) == identity(hit);
        });
        if (duplicate != hits.end()) {
            if (!nearer(hit, *duplicate))
                continue;
            hits.erase(duplicate);
        } else if (hits.size() == search.limit)
            hits.pop_back();
        hits.insert(std::lower_bound(hits.begin(), hits.end(), hit, nearer), hit);
    }
    return hits;
}
} // namespace earthforge
