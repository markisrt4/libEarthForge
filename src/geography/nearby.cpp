#include "earthforge/geography/feature_model.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <mathforge/geodesy/segment.hpp>
#include <stdexcept>
#include <tuple>

namespace earthforge {
namespace {
// A coincident segment also handles singleton features with the same
// stable endpoint-distance contract as ordinary minor arcs.
double feature_distance_m(const GeographicFeature& feature, GeographicPoint origin) {
    const mathforge::GeodeticPoint query{origin.latitude_rad, origin.longitude_rad};
    double best = std::numeric_limits<double>::infinity();
    for (const auto& path : feature.paths) {
        for (std::size_t i = path.size() == 1 ? 0 : 1; i < path.size(); ++i) {
            const auto first = path[i == 0 ? 0 : i - 1];
            const auto second = path[i];
            best = std::min(best, mathforge::segment_distance_m(
                query, {first.latitude_rad, first.longitude_rad},
                {second.latitude_rad, second.longitude_rad}, mathforge::mean_earth));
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
            hit.distance_m = feature_distance_m(f, search.center);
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
