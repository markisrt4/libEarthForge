#pragma once
#include "earthforge/scene/overlays.hpp"

namespace earthforge {
/** @brief Adapt an SI ground frame to a generic report at the given monotonic time.
 * @param frame Display pose. @param id Stable key. @param time_s Report seconds.
 * @param hz Nominal frequency. @return Ground report. */
inline Entity ground_entity(const VehicleFrame& frame, std::string id, double time_s, double hz) {
    Entity e;
    e.id = std::move(id);
    e.position = frame.position;
    e.heading_rad = frame.heading_rad;
    e.timestamp_s = time_s;
    e.update_hz = hz;
    return e;
}
/** @brief Adapt an SI aviation report without converting pressure or MSL heights.
 * @param plane Source track. @param time_s Report seconds. @param hz Nominal frequency.
 * @return Report keyed by source identity. */
inline Entity airborne_entity(const Aircraft& plane, double time_s, double hz) {
    auto e = ground_entity({plane.position, plane.heading_rad}, plane.icao, time_s, hz);
    e.label = plane.callsign;
    e.altitude = plane.altitude;
    e.pitch_rad = plane.pitch_rad;
    e.roll_rad = plane.roll_rad;
    return e;
}
} // namespace earthforge
