// Adapted from ORC route_overlay.js, poi_overlay.js and aircraft_style.hpp.
#include "earthforge/scene/overlay_primitives.hpp"

namespace earthforge {
std::vector<OverlayPrimitive> overlay_primitives(const Overlays& overlays) {
    const auto& scene = overlays.snapshot();
    std::vector<OverlayPrimitive> result;
    auto marker = [&](const GeographicPoint& p, std::uint32_t rgb, double diameter_px) {
        result.push_back({{&p, 1}, rgb, diameter_px, 1});
    };
    const auto& route = scene.route;
    if (!route.points.empty()) {
        result.push_back({route.points, 0, 9, 0.72});
        result.push_back({route.points, route_color(route), 5, 1});
    }
    if (route.destination) marker(*route.destination, 0xbfff55, 13);
    if (route.maneuver) marker(*route.maneuver, 0xffd24a, 12);
    for (const auto& poi : scene.pois)
        marker(poi.position, poi_color(poi.category), poi.id == overlays.hovered() ? 25 : 19);
    for (const auto& plane : scene.aircraft) {
        if (!plane.trail.empty()) result.push_back({plane.trail, 0xffca55, 2, 0.75});
        marker(plane.position, plane.selected ? 0xffca55 : 0xffffff, 24*aircraft_scale(plane));
    }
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
    return result;
}
}
