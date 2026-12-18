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

/** @brief Immediate map camera control on the owning renderer thread.
 * The implementation retains no references to requests. No asynchronous
 * operations or cancellation are exposed through this interface.
 */
class CameraIf {
  public:
    /** @brief Release camera resources on the owning thread. */
    virtual ~CameraIf();

    /** @brief Query the range accepted by this camera.
     * @return Inclusive bounds before backend-specific availability checks.
     */
    virtual CameraLimits limits() const noexcept { return {}; }

    /** @brief Apply a finite aircraft camera pose.
     * @param pose Ellipsoid-referenced eye with pitch in [-pi/2, pi/2].
     * @return False for unsupported or invalid poses, without mutation.
     */
    bool set_flight_view(const FlightView& pose);
    /** @brief Inspect the current flight pose.
     * @return Active eye or null in map mode.
     */
    virtual std::optional<FlightView> flight_view() const { return {}; }

    /** @brief Request an immediate view change.
     * @param view Finite map pose with pitch in [0, pi/2] radians.
     * @return False for unsupported views, leaving the previous view intact.
     * @throws std::invalid_argument Invalid coordinates, pitch or nonfinite values.
     */
    bool set_view(const MapCamera& view);

    /** @brief Observe the actual view, including changes from native gestures.
     * @return Retained map pose by value during flight, otherwise current map pose in the same
     * frame as set_view.
     */
    virtual MapCamera view() const = 0;

  private:
    virtual bool apply_flight(const FlightView&) { return false; }
    /** @brief Apply a validated pose without silently clamping backend limits.
     * @param view Borrowed request valid only for this call.
     * @return True on application, false if unsupported.
     */
    virtual bool apply_view(const MapCamera& view) = 0;
};
} // namespace earthforge
