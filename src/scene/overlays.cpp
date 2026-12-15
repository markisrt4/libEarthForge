// ORC aircraft_style.hpp, poi_hover_hit.hpp and Cesium overlays, docs/OpenRoadCode-LICENSE.
#include "earthforge/scene/overlays.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace {
bool valid_line(const Polyline& line) {
    return line.size() != 1 && std::all_of(line.begin(), line.end(), valid_point);
}
}
void Overlays::replace(OverlaySnapshot next) {
    if (next.vehicle && (!valid_point(next.vehicle->position) ||
        !std::isfinite(next.vehicle->heading_rad.value_or(0))))
        throw std::invalid_argument("Invalid vehicle marker");
    auto& route = next.route;
    if (!valid_line(route.points) || (route.destination && !valid_point(*route.destination)) ||
        (route.maneuver && !valid_point(*route.maneuver)))
        throw std::invalid_argument("Invalid route");
    if (route.complete) route.maneuver.reset();
    std::set<std::string_view> ids;
    for (const auto& item : next.aircraft) {
        if (item.icao.empty() || !ids.insert(item.icao).second || !valid_point(item.position) ||
            !valid_line(item.trail) || !std::isfinite(item.heading_rad.value_or(0)) ||
            (item.altitude && !std::isfinite(item.altitude->altitude_m)))
            throw std::invalid_argument("Invalid aircraft");
    }
    ids.clear();
    for (const auto& poi : next.pois)
        if (poi.id.empty() || !ids.insert(poi.id).second || !valid_point(poi.position))
            throw std::invalid_argument("Invalid POI");
    state_ = std::move(next);
    hovered_.clear();
}

bool Overlays::hover(std::string_view id) {
    for (const auto& poi : state_.pois) {
        if (poi.id == id) {
            hovered_ = poi.id;
            return true;
        }
    }
    hovered_.clear();
    return false;
}

std::uint32_t poi_color(std::string_view category) {
    if (category == "fuel") return 0xf15a16;
    if (category == "grocery") return 0x84ce1f;
    if (category == "food") return 0xd49a38;
    if (category == "bus" || category == "transit") return 0x376fd8;
    if (category == "rail") return 0x7a5bd8;
    if (category == "tram-subway") return 0xd84fa3;
    return 0x777777;
}

double aircraft_scale(const Aircraft& aircraft) {
    constexpr double height_m[] = {0, 1524, 3048, 4572, 6096, 9144, 12192};
    constexpr double scale[] = {1, 0.833333, 0.708333, 0.583333, 0.5, 0.375, 0.291667};
    const double h = aircraft.altitude ? aircraft.altitude->altitude_m : 4572;
    if (h <= 0) return scale[0];
    for (std::size_t i = 1; i < std::size(height_m); ++i) {
        if (h <= height_m[i])
            return std::lerp(scale[i-1], scale[i], (h-height_m[i-1])/(height_m[i]-height_m[i-1]));
    }
    return scale[6];
}
}
