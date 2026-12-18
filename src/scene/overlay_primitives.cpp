// Adapted from ORC route_overlay.js, poi_overlay.js and aircraft_style.hpp.
#include "earthforge/scene/overlay_primitives.hpp"

#include <algorithm>
#include <stdexcept>

#include "legacy_markers.hpp"
namespace earthforge {
void LayerLayout::reorder(std::array<Layer, 5> order) {
    std::array<bool, 5> seen{};
    for (auto layer : order) {
        const auto index = static_cast<std::size_t>(layer);
        if (index >= seen.size() || seen[index])
            throw std::invalid_argument("Invalid layer order");
        seen[index] = true;
    }
    order_ = order;
}
std::size_t LayerLayout::rank(Layer layer) const {
    return std::find(order_.begin(), order_.end(), layer) - order_.begin();
}
std::vector<OverlayPrimitive> overlay_primitives(const Overlays& overlays,
                                                 const LayerLayout& layout) {
    const auto& scene = overlays.snapshot();
    std::vector<OverlayPrimitive> result;
    Layer layer = Layer::route;
    std::string_view id = "route";
    auto marker = [&](const GeographicPoint& p, std::uint32_t rgb, double diameter_px) {
        result.push_back({{&p, 1}, rgb, diameter_px, 1, {}, layer, id});
    };
    const auto& route = scene.route;
    if (!route.points.empty()) {
        result.push_back({route.points, 0, 9, 0.72, {}, layer, id});
        result.push_back({route.points, route_color(route), 5, 1, {}, layer, id});
    }
    if (route.destination)
        marker(*route.destination, 0xbfff55, 13);
    if (route.maneuver)
        marker(*route.maneuver, 0xffd24a, 12);
    layer = Layer::pois;
    for (const auto& poi : scene.pois) {
        id = poi.id;
        marker(poi.position, poi_color(poi.category), poi.id == overlays.hovered() ? 25 : 19);
    }
    append_legacy_markers(scene, result);
    auto markers = entity_primitives(overlays.entities(), layout);
    if (result.empty())
        return markers;
    result.insert(result.end(), markers.begin(), markers.end());
    std::erase_if(result, [&](const auto& p) { return !layout.visible(p.layer); });
    const auto before = [&](const auto& a, const auto& b) {
        return layout.rank(a.layer) < layout.rank(b.layer);
    };
    if (!std::is_sorted(result.begin(), result.end(), before))
        std::stable_sort(result.begin(), result.end(), before);
    return result;
}
std::vector<OverlayPrimitive> entity_primitives(const Entities& inventory,
                                                const LayerLayout& layout) {
    constexpr Layer layer = Layer::entities;
    if (!layout.visible(layer))
        return {};
    std::vector<OverlayPrimitive> result;
    result.reserve(inventory.tracks().size() + 1);
    std::string_view id;
    auto marker = [&](const GeographicPoint& p, std::uint32_t rgb, double diameter_px) {
        result.push_back({{&p, 1}, rgb, diameter_px, 1, {}, layer, id});
    };
    for (const auto& [key, track] : inventory.tracks()) {
        const auto& e = track.display;
        if (!e.visible || !inventory.visible(e.layer))
            continue;
        id = key;
        const auto start = result.size();
        if (track.history.size() > 1)
            result.push_back({track.history, 0xffca55, 2, 0.75, {}, layer, id});
        const auto image = inventory.icon(e.icon);
        const double size = image ? std::max(image->width_px, image->height_px) : 14;
        if (track.selected)
            marker(e.position, 0xffca55, size + 6);
        marker(e.position, 0xffffff, size);
        auto& p = result.back();
        p.icon = image;
        p.icon_key = e.icon;
        p.label = e.label;
        if (image)
            p.heading_rad = e.heading_rad.value_or(0);
        for (auto i = start; i < result.size(); ++i) {
            result[i].priority = e.layer;
            if (result[i].vertices.size() == 1 && e.altitude &&
                e.altitude->reference == AltitudeReference::ellipsoid)
                result[i].height_m = e.altitude->altitude_m;
        }
    }
    const auto before = [](const auto& a, const auto& b) { return a.priority < b.priority; };
    if (!std::is_sorted(result.begin(), result.end(), before))
        std::stable_sort(result.begin(), result.end(), before);
    return result;
}
} // namespace earthforge
