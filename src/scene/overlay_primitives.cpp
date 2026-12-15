// Adapted from ORC route_overlay.js, poi_overlay.js and aircraft_style.hpp.
#include "earthforge/scene/overlay_primitives.hpp"

#include <algorithm>
#include <stdexcept>

namespace earthforge {
void LayerLayout::reorder(std::array<Layer,5> order) {
    std::array<bool,5> seen{};
    for (auto layer : order) {
        const auto index = static_cast<std::size_t>(layer);
        if (index >= seen.size() || seen[index]) throw std::invalid_argument("Invalid layer order");
        seen[index] = true;
    }
    order_ = order;
}
std::size_t LayerLayout::rank(Layer layer) const {
    return std::find(order_.begin(), order_.end(), layer) - order_.begin();
}
std::vector<OverlayPrimitive> overlay_primitives(const Overlays& overlays, const LayerLayout& layout) {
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
    if (route.destination) marker(*route.destination, 0xbfff55, 13);
    if (route.maneuver) marker(*route.maneuver, 0xffd24a, 12);
    layer = Layer::pois;
    for (const auto& poi : scene.pois) {
        id = poi.id;
        marker(poi.position, poi_color(poi.category), poi.id == overlays.hovered() ? 25 : 19);
    }
    layer = Layer::aircraft;
    for (const auto& plane : scene.aircraft) {
        id = plane.icao;
        if (!plane.trail.empty()) result.push_back({plane.trail, 0xffca55, 2, 0.75, {}, layer, id});
        marker(plane.position, plane.selected ? 0xffca55 : 0xffffff, 24*aircraft_scale(plane));
        if (plane.altitude && plane.altitude->reference == AltitudeReference::ellipsoid)
            result.back().height_m = plane.altitude->altitude_m;
    }
    layer = Layer::vehicle;
    id = "vehicle";
    if (scene.vehicle) {
        const auto& vehicle = *scene.vehicle;
        if (vehicle.heading_rad) {
            marker(vehicle.position, 0x168bd1, 32);
            result.back().vehicle_heading_rad = vehicle.heading_rad;
        } else {
            marker(vehicle.position, 0xffffff, 18);
            marker(vehicle.position, 0x168bd1, 14);
        }
    }
    std::erase_if(result, [&](const auto& p) { return !layout.visible(p.layer); });
    std::stable_sort(result.begin(), result.end(), [&](const auto& a, const auto& b) {
        return layout.rank(a.layer) < layout.rank(b.layer);
    });
    return result;
}
}
