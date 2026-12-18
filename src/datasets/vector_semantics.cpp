#include "mvt.hpp"
#include <charconv>
#include <cmath>

namespace earthforge::mvt {
/** @brief Original MVT fields indexed by source name.
 */
using Tags = std::map<std::string, std::string>;
/** @brief Look up a source field.
 * @param tags Original attributes.
 * @param key Field name.
 * @return Text or an empty string if absent.
 */
std::string tag(const Tags& tags, const char* key) {
    auto it = tags.find(key);
    return it == tags.end() ? std::string{} : it->second;
}
/** @brief Parse a numeric source field.
 * @tparam T Destination number type.
 * @param tags Source attributes.
 * @param key Field name.
 * @return Parsed value or no value on failure.
 */
template <class T> std::optional<T> number(const Tags& tags, const char* key) {
    const auto s = tag(tags, key);
    T value{};
    const auto result = std::from_chars(s.data(), s.data() + s.size(), value);
    if (result.ec != std::errc{} || result.ptr != s.data() + s.size() || !std::isfinite(value))
        return {};
    return value;
}
/** @brief Assign typed metadata and zoom limits from vector attributes.
 * @param f Feature to populate.
 * @param layer MVT layer name.
 * @param corridors Restrict transport to major corridors.
 * @return Whether to retain this feature.
 */
bool classify(GeographicFeature& f, std::string_view layer, bool corridors) {
    const auto& t = f.attributes;
    const auto kind = tag(t, "class");
    f.name = tag(t, "name");
    if (layer == "transportation") {
        RoadFeature r;
        if (kind == "motorway" || kind == "trunk") {
            r.classification = MapFeature::freeway;
            f.minimum_zoom = 2;
        } else if (corridors)
            return false;
        else if (kind == "primary") {
            r.classification = MapFeature::primary;
            f.minimum_zoom = 8;
        } else if (kind == "secondary" || kind == "tertiary") {
            r.classification = MapFeature::secondary;
            f.minimum_zoom = 10;
        } else if (kind == "minor" || kind == "residential" || kind == "unclassified" ||
                   kind == "living_street")
            f.minimum_zoom = 12.5;
        else if (kind == "service") {
            r.classification = MapFeature::service;
            f.minimum_zoom = 14;
        } else if (kind == "path" || kind == "track") {
            r.classification = MapFeature::paths;
            f.minimum_zoom = 14;
        } else
            return false;
        r.layer = number<int>(t, "layer").value_or(0);
        r.reference = tag(t, "ref");
        r.surface = tag(t, "surface");
        r.bridge = tag(t, "brunnel") == "bridge" || tag(t, "bridge") == "yes" ||
                   tag(t, "bridge") == "1";
        r.tunnel = tag(t, "brunnel") == "tunnel" || tag(t, "tunnel") == "yes" ||
                   tag(t, "tunnel") == "1";
        f.data = std::move(r);
    } else if (corridors)
        return false;
    else if (layer == "building") {
        BuildingFeature b;
        b.height_m = number<double>(t, "height");
        if (b.height_m)
            b.source = HeightSource::reported;
        else {
            b.height_m = number<double>(t, "render_height");
            if (b.height_m)
                b.source = HeightSource::estimated;
        }
        b.minimum_height_m = number<double>(t, "min_height")
                                 .value_or(number<double>(t, "render_min_height").value_or(0));
        if (b.minimum_height_m < 0)
            b.minimum_height_m = 0;
        if (b.height_m && *b.height_m <= b.minimum_height_m) {
            b.height_m.reset();
            b.source = HeightSource::unknown;
        }
        b.levels = number<unsigned>(t, "building:levels");
        b.material = tag(t, "building:material");
        b.roof_shape = tag(t, "roof:shape");
        f.minimum_zoom = 12.5;
        f.data = std::move(b);
    } else if (layer == "boundary") {
        PoliticalFeature p;
        p.admin_level = number<unsigned>(t, "admin_level");
        p.kind = tag(t, "disputed") == "1"       ? BoundaryKind::disputed
                 : p.admin_level.value_or(2) > 2 ? BoundaryKind::state
                                                 : BoundaryKind::country;
        p.left = tag(t, "adm0_l");
        p.right = tag(t, "adm0_r");
        f.data = std::move(p);
    } else
        return false;
    return true;
}
} // namespace earthforge::mvt
