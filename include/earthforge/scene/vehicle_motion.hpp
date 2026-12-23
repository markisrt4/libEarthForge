#pragma once
#include "earthforge/interfaces/camera_if.hpp"
#include <optional>

namespace earthforge {
/** @brief Visual WGS84 fix. Angles are clockwise from true north. */
struct VehicleFrame {
    GeographicPoint position;          ///< Displayed WGS84 location.
    std::optional<double> heading_rad; ///< True heading in radians or unknown.
    /** @brief Compare stored values exactly.
     * @param other Value in the same representation.
     * @return True if all fields match.
     */
    bool operator==(const VehicleFrame& other) const = default;
};

/** @brief Non-owning navigation operations using ORC's visual sphere. */
struct MotionMath {
    /** @brief Surface separation in metres between two WGS84 points. */
    double (*distance_m)(GeographicPoint, GeographicPoint);
    /** @brief Project from WGS84 position along a true bearing by a ground distance. */
    GeographicPoint (*destination)(GeographicPoint, double bearing_rad, double distance_m);
};

/** @brief Native spherical visual navigation using radius 6378137 metres.
 * @return Stateless operations requiring no interpreter or external runtime.
 */
MotionMath native_motion_math() noexcept;

/** @brief Bind navigationforge.geospatial in an initialized Python host.
 * @return Functions valid until interpreter shutdown. Requires earthforge_navigation.
 */
MotionMath navigation_math();

/** @brief Frame-driven presentation on one thread, independent of authoritative fixes. */
class VehicleMotion {
  public:
    /** @brief Bind navigation operations. @param math Both functions are required. */
    explicit VehicleMotion(MotionMath math);
    /** @brief Inspect navigation fallback.
     * @return True if an operation failed and motion fell back to the last received fix.
     */
    bool degraded() const noexcept { return degraded_; }
    /** @brief Retarget the visual marker without changing telemetry.
     * @param fix Finite WGS84 pose.
     * @param course_rad Optional true course.
     * @param speed_m_s Optional nonnegative speed.
     * @param smooth False for cached or immediate updates.
     * @param now_s Monotonic timestamp in seconds.
     * @throws std::invalid_argument Invalid input or decreasing time.
     */
    void update(VehicleFrame fix, std::optional<double> course_rad, std::optional<double> speed_m_s,
                bool smooth, double now_s);
    /** @brief Advance at most 1.5 s past the fix.
     * @param now_s Monotonic timestamp in seconds.
     * @return Visual pose or null before first fix.
     * @throws std::invalid_argument Invalid timestamp.
     */
    std::optional<VehicleFrame> sample(double now_s);

  private:
    MotionMath math_;
    VehicleFrame fix_{};
    std::optional<VehicleFrame> display_;
    std::optional<double> course_rad_, speed_m_s_, clock_s_;
    double fix_s_ = 0, age_s_ = 0;
    bool smooth_ = false;
    bool degraded_ = false;
};

/** @brief Gesture suspension persists until explicit recenter. */
class VehicleFollow {
  public:
    /** @brief Handle an explicit follow control. @param value Requested state. */
    void set_enabled(bool value) {
        suspended_ = !value;
        enabled_ = value;
    }
    /** @brief Suspend following on direct gestures. */
    void suspend() { set_enabled(false); }
    /** @brief Process queued camera input. @param follow Whether to follow position. */
    void camera_update(bool follow) {
        if (!follow)
            suspend();
        else if (!suspended_)
            enabled_ = true;
    }
    /** @brief Query follow mode. @return True while tracking. */
    bool enabled() const { return enabled_; }
    /** @brief Recenter without changing orientation or zoom.
     * @param camera Borrowed renderer camera.
     * @param frame Current visual marker.
     * @return True if tracking and the camera accepted the pose.
     */
    bool apply(CameraIf& camera, const VehicleFrame& frame) const;

  private:
    bool suspended_ = false, enabled_ = false;
};
} // namespace earthforge
