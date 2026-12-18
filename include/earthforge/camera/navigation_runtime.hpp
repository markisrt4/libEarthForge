#pragma once
#include "earthforge/camera/flight_camera.hpp"
#include <memory>

namespace earthforge {
/** @brief Own the embedded interpreter or borrow a running one on the main thread.
 * Keep one owner alive until all navigation clients and calling threads have stopped.
 */
class NavigationRuntime {
  public:
    /** @brief Initialize and check NavigationForge imports.
     * @param error Diagnostic on failure, cleared on success.
     * @return Owner, or null if initialization or import failed.
     */
    static std::unique_ptr<NavigationRuntime> start(std::string& error);
    /** @brief Release owned Python resources on the creating thread. */
    ~NavigationRuntime();
    /** @brief Interpreter ownership cannot be copied.
     * @param other Existing runtime.
     */
    NavigationRuntime(const NavigationRuntime& other) = delete;
    /** @brief Interpreter ownership cannot be reassigned.
     * @param other Existing runtime.
     * @return Unavailable because assignment is deleted.
     */
    NavigationRuntime& operator=(const NavigationRuntime& other) = delete;

  private:
    NavigationRuntime() = default;
    bool owned_ = false;
    void* thread_state_ = nullptr;
};
/** @brief Project an ellipsoid-referenced aircraft using navigationforge.camera.
 * @param plane Complete validated track.
 * @param mode Chase, orbit or cockpit.
 * @param elapsed_s Orbit phase time in seconds.
 * @return Geodetic eye and NED attitude.
 * @throws std::runtime_error Interpreter or projection unavailable.
 */
FlightView navigation_flight_view(const Aircraft& plane, FlightMode mode, double elapsed_s);
} // namespace earthforge
