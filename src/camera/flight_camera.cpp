#include "earthforge/camera/flight_camera.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace earthforge {
FlightResult track_flight(CameraIf& camera, const OverlaySnapshot& scene, std::string_view icao,
                          FlightMode mode, double elapsed_s, FlightProjector project) {
    if (!camera.limits().flight)
        return FlightResult::unsupported;
    if (!project)
        return FlightResult::navigation_unavailable;
    if (!std::isfinite(elapsed_s) || elapsed_s < 0 || icao.empty() ||
        (mode != FlightMode::cockpit && mode != FlightMode::orbit && mode != FlightMode::chase))
        return FlightResult::invalid_request;
    auto it = std::find_if(scene.aircraft.begin(), scene.aircraft.end(),
                           [&](const Aircraft& item) { return item.icao == icao; });
    if (it == scene.aircraft.end())
        return FlightResult::missing_target;
    if (!it->altitude ||
        (mode == FlightMode::cockpit ? (!it->heading_rad || !it->pitch_rad || !it->roll_rad)
                                     : (!it->course_rad && !it->heading_rad)))
        return FlightResult::missing_pose;
    if (it->altitude->reference != AltitudeReference::ellipsoid)
        return FlightResult::wrong_datum;
    FlightView pose;
    try {
        pose = project(*it, mode, elapsed_s);
    } catch (const std::exception&) {
        return FlightResult::navigation_unavailable;
    }
    return camera.set_flight_view(pose) ? FlightResult::applied : FlightResult::rejected;
}
} // namespace earthforge
