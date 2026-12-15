#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include "earthforge/scene/vehicle_motion.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace earthforge {
enum class AircraftKind { standard, light, rotor };
enum class AltitudeReference { ellipsoid, mean_sea_level, pressure, unknown };
struct AircraftAltitude {
    double altitude_m;
    AltitudeReference reference;
};
/** @brief WGS84 track with optional true heading clockwise from north. */
struct Aircraft {
    std::string icao, callsign;
    GeographicPoint position;
    AircraftKind kind = AircraftKind::standard;
    std::optional<AircraftAltitude> altitude;
    std::optional<double> heading_rad;
    Polyline trail;
    bool selected = false;
};
/** @brief Active ground route in WGS84 radians. Empty geometry clears the line. */
struct Route {
    Polyline points;
    std::optional<GeographicPoint> destination, maneuver;
    std::string instruction;
    bool off_route = false, complete = false;
};
/** @brief Visible search result at a WGS84 ground position. */
struct Poi {
    std::string id, label, category;
    GeographicPoint position;
};
struct OverlaySnapshot {
    std::vector<Aircraft> aircraft;
    Route route;
    std::vector<Poi> pois;
    std::optional<VehicleFrame> vehicle;
};

/** @brief Single-threaded, owned presentation state. */
class Overlays {
public:
    /** @brief Publish after validation and discard stale hover.
     * @param next Entire replacement state.
     * @throws std::invalid_argument Invalid geometry, duplicate or empty identity.
     */
    void replace(OverlaySnapshot next);
    /** @brief Resolve a native hit against current results.
     * @param id Full POI identity, empty to clear.
     * @return True if the hit is visible.
     */
    bool hover(std::string_view id);
    /** @brief Read current hit. @return ID valid until hover or replacement. */
    std::string_view hovered() const noexcept { return hovered_; }
    /** @brief Read presentation state. @return Reference valid until replacement. */
    const OverlaySnapshot& snapshot() const noexcept { return state_; }
private:
    OverlaySnapshot state_;
    std::string hovered_;
};

/** @brief Pick the ORC route color. @param route Active route. @return Packed sRGB. */
constexpr std::uint32_t route_color(const Route& route) {
    return route.off_route ? 0xff633f : 0x35bfff;
}
/** @brief Resolve category styling. @param category Lowercase key. @return Packed sRGB. */
std::uint32_t poi_color(std::string_view category);
/** @brief Resolve icon scaling. @param aircraft Tracked aircraft. @return Dimensionless scale. */
double aircraft_scale(const Aircraft& aircraft);
}
