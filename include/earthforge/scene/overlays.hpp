#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include "earthforge/scene/entities.hpp"
#include "earthforge/scene/vehicle_motion.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace earthforge {
/** @brief Icon family for an aircraft. */
enum class AircraftKind { standard, light, rotor };
/** @brief Legacy altitude spelling. */
using AircraftAltitude = EntityAltitude;
/** @brief WGS84 track with optional true heading clockwise from north. */
struct Aircraft {
    std::string icao;                           ///< Stable transponder identity.
    std::string callsign;                       ///< Aircraft display label.
    GeographicPoint position;                   ///< Current WGS84 surface location.
    AircraftKind kind = AircraftKind::standard; ///< Aircraft display category.
    std::optional<AircraftAltitude> altitude;   ///< Optional reported altitude.
    std::optional<double> heading_rad;          ///< Clockwise angle from north when known.
    Polyline trail;                             ///< Prior track in time order.
    std::optional<double> course_rad;           ///< True ground course clockwise from north.
    std::optional<double> pitch_rad;            ///< Body pitch above horizontal.
    std::optional<double> roll_rad;             ///< Right-wing-down body roll.
    bool selected = false;                      ///< Whether to highlight the aircraft.
};
/** @brief Active ground route in WGS84 radians. Empty geometry clears the line. */
struct Route {
    Polyline points;                            ///< Route shape in travel order.
    std::optional<GeographicPoint> destination; ///< Destination anchor.
    std::optional<GeographicPoint> maneuver;    ///< Next instruction anchor.
    std::string instruction;                    ///< Maneuver label supplied by navigation.
    bool off_route = false;                     ///< Whether the vehicle deviates from the route.
    bool complete = false;                      ///< Suppress next maneuver after arrival.
};
/** @brief Visible search result at a WGS84 ground position. */
struct Poi {
    std::string id;           ///< Stable search identity.
    std::string label;        ///< Search result display label.
    std::string category;     ///< Semantic style key.
    GeographicPoint position; ///< Current WGS84 surface location.
};
/** @brief Independent layers published as a single update. */
struct OverlaySnapshot {
    std::vector<Aircraft> aircraft;      ///< Visible tracks keyed by ICAO.
    Route route;                         ///< Current navigation presentation.
    std::vector<Poi> pois;               ///< Currently visible search results.
    std::optional<VehicleFrame> vehicle; ///< Interpolated vehicle state when available.
};

/** @brief Single-threaded, owned presentation state. */
class Overlays {
  public:
    /** @brief Access generic tracks. @return Scene-owned inventory. */
    Entities& entities() { return entities_; }
    /** @brief Inspect generic tracks. @return Borrowed inventory. */
    const Entities& entities() const { return entities_; }
    /** @brief Publish after validation and discard stale hover.
     * @param next Entire replacement state.
     * @throws std::invalid_argument Invalid geometry, duplicate or empty identity.
     */
    void replace(OverlaySnapshot next);
    /** @brief Replace only visible search results and clear hover.
     * @param pois New search results, validated before publication.
     */
    void update_pois(std::vector<Poi> pois);
    /** @brief Replace only the active route. @param route New validated route. */
    void update_route(Route route);
    /** @brief Replace only traffic. @param aircraft Complete current traffic snapshot. */
    void update_aircraft(std::vector<Aircraft> aircraft);
    /** @brief Replace only the displayed vehicle. @param vehicle Pose or null to clear. */
    void update_vehicle(std::optional<VehicleFrame> vehicle);
    /** @brief Update one live track with bounded position history.
     * @param plane Current report. Explicit trails replace prior history.
     * @param limit Maximum retained positions, at least two.
     */
    void update_track(Aircraft plane, std::size_t limit = 256);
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
    Entities entities_;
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
} // namespace earthforge
