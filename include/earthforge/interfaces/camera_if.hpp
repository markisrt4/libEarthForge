#pragma once
#include "earthforge/interfaces/camera_types.hpp"

namespace earthforge {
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
