#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <limits>
#include <numbers>
#include <optional>

namespace earthforge {
/** @brief WGS84 surface target and map orientation in the local tangent frame.
 * Bearing increases clockwise from true north. Pitch is zero looking straight
 * down and increases toward the horizon. Zoom is dimensionless, with a
 * 512-pixel-wide Web Mercator world at level zero and doubling per level.
 */
struct MapCamera {
    GeographicPoint center; ///< Surface target in WGS84 radians.
    double zoom_level;      ///< Dimensionless map level.
    double bearing_rad;     ///< Clockwise rotation from true north.
    double pitch_rad;       ///< Angle from nadir toward the horizon.
    /** @brief Compare stored values exactly.
     * @param other Value in the same representation.
     * @return True if all fields match.
     */
    bool operator==(const MapCamera& other) const = default;
};

/** @brief Resolve the local Web Mercator scale shared by gestures and globe range.
 * @param view Valid map view within native zoom and latitude limits.
 * @return Ground metres per framebuffer pixel at the target.
 */
double ground_metres_per_pixel(const MapCamera& view) noexcept;

/** @brief WGS84 eye and active forward/right/down orientation in local north/east/down. */
struct FlightView {
    GeographicPoint eye; ///< Geodetic eye position in radians.
    double altitude_m;   ///< Signed height above WGS84 ellipsoid.
    double heading_rad;  ///< Clockwise from north.
    double pitch_rad;    ///< Positive above the horizon.
    double roll_rad;     ///< Positive right wing down.
};

/** @brief Inclusive operating range of a surface-target camera. */
struct CameraLimits {
    double minimum_zoom_level = std::numeric_limits<double>::lowest(); ///< Lowest map level.
    double maximum_zoom_level = std::numeric_limits<double>::max();    ///< Highest map level.
    double maximum_latitude_rad = std::numbers::pi / 2;                ///< Absolute latitude limit.
    double maximum_tilt_rad = std::numbers::pi / 2; ///< Maximum angle from nadir.
    bool flight = false; ///< Supports geodetic eye poses with full attitude.
};
} // namespace earthforge
