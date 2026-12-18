#pragma once
#include "earthforge/scene/overlay_primitives.hpp"

namespace earthforge {
// ORC compatibility policy, see docs/OpenRoadCode-LICENSE.
/** @brief Append compatibility markers in presentation order.
 * @param scene Source snapshot that owns marker positions.
 * @param result Destination primitives borrowing the snapshot.
 */
inline void append_legacy_markers(const OverlaySnapshot& scene,
                                  std::vector<OverlayPrimitive>& result) {
    Layer layer = Layer::aircraft;
    std::string_view id;
    auto marker = [&](const GeographicPoint& p, std::uint32_t rgb, double diameter_px) {
        result.push_back({{&p, 1}, rgb, diameter_px, 1, {}, layer, id});
    };
    for (const auto& plane : scene.aircraft) {
        id = plane.icao;
        if (!plane.trail.empty())
            result.push_back({plane.trail, 0xffca55, 2, 0.75, {}, layer, id});
        marker(plane.position, plane.selected ? 0xffca55 : 0xffffff, 24 * aircraft_scale(plane));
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
}
} // namespace earthforge
