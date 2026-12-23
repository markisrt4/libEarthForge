#pragma once
#include "earthforge/scene/overlays.hpp"
#include "earthforge/scene/vehicle_motion.hpp"
#include <string>
#include <string_view>

namespace earthforge {
/** @brief Replace a single ORC GeoJSON overlay while preserving other layers.
 * @param payload Borrowed set_route, set_aircraft or set_poi_results JSON.
 * @param overlays Presentation state on the owner thread.
 * @return False on malformed or unsupported input, leaving state unchanged.
 */
bool apply_orc_overlay(std::string_view payload, Overlays& overlays);

/** @brief Single-threaded ORC map.command payload adapter. The host owns transport. */
class OrcPresentation {
  public:
    /** @brief Bind visual motion. @param math Host navigation functions. */
    explicit OrcPresentation(MotionMath math) : motion_(math) {}
    /** @brief Handle one camera, follow or position JSON payload.
     * @param payload Borrowed UTF-8 command with legacy degree fields.
     * @param camera Borrowed live renderer camera.
     * @param now_s Monotonic time in seconds.
     * @return False for malformed or unsupported requests.
     */
    bool command(std::string_view payload, CameraIf& camera, double now_s);
    /** @brief Sample the marker and apply active follow.
     * @param camera Borrowed renderer camera.
     * @param now_s Monotonic time in seconds.
     * @return Display pose or no fix.
     * @throws std::runtime_error Camera rejected the follow target.
     */
    std::optional<VehicleFrame> advance(CameraIf& camera, double now_s);
    /** @brief Suspend tracking on a direct user gesture. */
    void gesture() { follow_.suspend(); }
    /** @brief Read the newest changed map.camera.changed payload, without sending.
     * @param camera Borrowed actual view source.
     * @param now_s Monotonic time in seconds.
     * @return Legacy JSON or null while gated, unchanged or throttled.
     */
    std::optional<std::string> feedback(const CameraIf& camera, double now_s);

  private:
    VehicleMotion motion_;
    VehicleFollow follow_;
    bool ready_ = false;
    std::optional<MapCamera> last_;
    double last_s_ = 0;
};
} // namespace earthforge
