#pragma once
#include "earthforge/scene/overlays.hpp"

namespace earthforge {
/** @brief Ground-target camera controls on the renderer thread.
 * The camera is borrowed for the lifetime of the controls. Tracking targets
 * are resolved by identity on each frame, never by retained feature pointers.
 */
class CameraControls {
  public:
    /** @brief Bind controls to a live map camera.
     * @param camera Borrowed camera.
     * @param math Navigation functions used for ground displacement.
     * @param maximum_tilt_rad Largest allowed tilt from nadir in [0, pi/2].
     * @throws std::invalid_argument Invalid tilt limit or missing projection.
     */
    CameraControls(CameraIf& camera, MotionMath math, double maximum_tilt_rad);
    /** @brief Rotate about the current ground target.
     * @param delta_rad Clockwise rotation.
     * @return Whether accepted by the camera.
     */
    bool orbit(double delta_rad);
    /** @brief Set absolute tilt while retaining ground target and zoom.
     * @param tilt_rad Requested angle from nadir, clamped to the configured range.
     * @return Whether accepted by the camera.
     */
    bool tilt(double tilt_rad);
    /** @brief Pan relative to the view and suspend follow only on success.
     * @param right_m Ground displacement to screen right in metres.
     * @param up_m Ground displacement toward screen top in metres.
     * @return Whether a displacement was applied.
     */
    bool pan(double right_m, double up_m);
    /** @brief Zoom relative to the current map level, clamped to camera limits.
     * @param delta Relative zoom level.
     * @return Whether accepted.
     */
    bool zoom(double delta);
    /** @brief Fit a geographic rectangle in a north-up Web Mercator view.
     * @param southwest Lower latitude and western longitude.
     * @param northeast Upper latitude and eastern longitude; west > east crosses the date line.
     * @param width Framebuffer width in pixels.
     * @param height Framebuffer height in pixels.
     * @param padding Inset on each edge in pixels.
     * @return Whether a fitting view was accepted.
     */
    bool fit_bounds(GeographicPoint southwest, GeographicPoint northeast,
                    double width, double height, double padding);
    /** @brief Align to true north while retaining target, zoom and tilt.
     * @return Whether accepted.
     */
    bool north();
    /** @brief Restore a caller-owned map pose and suspend tracking on success.
     * @param view Requested map pose.
     * @return Whether accepted.
     */
    bool reset_view(const MapCamera& view);
    /** @brief Translate a drag in framebuffer pixels into ground displacement.
     * @param dx Horizontal displacement in pixels.
     * @param dy Vertical displacement in pixels.
     * @return Whether applied.
     */
    bool drag_pixels(double dx, double dy);
    /** @brief Explicitly resume vehicle tracking. */
    void follow_vehicle();
    /** @brief Select an aircraft by identity.
     * @param icao Nonempty ICAO identity copied into the controller.
     */
    void track_aircraft(std::string icao);
    /** @brief Track any visible entity, holding position during absence. @param id Stable key. */
    void track_entity(std::string id);
    /** @brief Apply generic tracking, retaining current zoom and orientation.
     * @param entities Borrowed tracks. @return True if idle or accepted. */
    bool advance_entities(const Entities& entities);
    /** @brief Suspend either follow mode after manual input. */
    void suspend();
    /** @brief Handle queued vehicle follow requests without undoing gestures.
     * @param follow Whether the incoming camera command requests follow.
     */
    void camera_update(bool follow);
    /** @brief Follow a current vehicle or aircraft, retaining orientation.
     * @param state Validated current display snapshot.
     * @return True when idle or applied. Missing targets hold the last camera position.
     */
    bool advance(const OverlaySnapshot& state);

  private:
    CameraIf& camera_;
    MotionMath math_;
    double maximum_tilt_rad_;
    VehicleFollow vehicle_;
    std::string target_id_;
};
} // namespace earthforge
