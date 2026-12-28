#pragma once
#include "earthforge/scene/overlays.hpp"

namespace earthforge {
/** @brief Aircraft-relative modes supported by the pose adapter. */
enum class FlightMode { chase, orbit, cockpit };
/** @brief Explicit outcomes for unsupported, unavailable or rejected flight requests. */
enum class FlightResult {
    applied,
    unsupported,
    missing_target,
    missing_pose,
    wrong_datum,
    invalid_request,
    navigation_unavailable,
    rejected
};
/** @brief Calculate an eye pose from a validated aircraft and elapsed seconds. */
using FlightProjector = FlightView (*)(const Aircraft&, FlightMode, double elapsed_s);

/** @brief Native MathForge aircraft projection (requires MathForge-enabled SDK). */
FlightView native_flight_view(const Aircraft& plane, FlightMode mode, double elapsed_s);

/** @brief Resolve a live track, then apply a NavigationForge eye pose on the owning thread.
 * @param camera Borrowed renderer camera. A successful set_view restores map mode.
 * @param scene Current validated track snapshot.
 * @param icao Stable track identity.
 * @param mode Requested aircraft-relative view.
 * @param elapsed_s Nonnegative seconds since entering the mode.
 * @param project Host projection or navigation_flight_view.
 * @return Explicit result. Failed requests leave the previous view intact.
 */
FlightResult track_flight(CameraIf& camera, const OverlaySnapshot& scene, std::string_view icao,
                          FlightMode mode, double elapsed_s, FlightProjector project);
} // namespace earthforge
