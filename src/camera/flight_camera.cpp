#include "earthforge/camera/flight_camera.hpp"
#ifdef EARTHFORGE_MATHFORGE
#include <mathforge/geodesy/spherical.hpp>
#include <mathforge/geometry/quaternion.hpp>
#include <numbers>
#endif
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace earthforge {
#ifdef EARTHFORGE_MATHFORGE
// Preserve NavigationForge camera policy while using native MathForge primitives.
FlightView native_flight_view(const Aircraft& plane, FlightMode mode, double elapsed_s) {
    if (!valid_point(plane.position) || !plane.altitude ||
        plane.altitude->reference != AltitudeReference::ellipsoid ||
        !std::isfinite(plane.altitude->altitude_m) || !std::isfinite(elapsed_s) ||
        elapsed_s < 0)
        throw std::invalid_argument("Invalid aircraft position, altitude or time");
    constexpr double pi = std::numbers::pi;
    mathforge::GeodeticPoint eye{plane.position.latitude_rad, plane.position.longitude_rad,
                                plane.altitude->altitude_m,
                                mathforge::AltitudeReference::Ellipsoid};
    eye = mathforge::normalized_geodetic(eye);
    mathforge::Quaternion attitude;
    if (mode == FlightMode::cockpit) {
        if (!plane.roll_rad || !plane.pitch_rad || !plane.heading_rad)
            throw std::invalid_argument("Missing cockpit attitude");
        attitude = mathforge::Quaternion::from_euler(*plane.roll_rad, *plane.pitch_rad,
                                                    *plane.heading_rad);
    } else {
        const auto course = plane.course_rad ? plane.course_rad : plane.heading_rad;
        if (!course || !std::isfinite(*course))
            throw std::invalid_argument("Missing or invalid aircraft course");
        double azimuth = *course + pi;
        double range = 180.0;
        double elevation = 0.22;
        if (mode == FlightMode::orbit) {
            azimuth += std::fmod(elapsed_s, 32.0) * pi / 16;
            range = std::hypot(430.0, 315.0);
            elevation = std::atan2(315.0, 430.0);
        } else if (mode != FlightMode::chase) {
            throw std::invalid_argument("Unknown flight mode");
        }
        const double horizontal = range * std::cos(elevation);
        const double north = horizontal * std::cos(azimuth);
        const double east = horizontal * std::sin(azimuth);
        eye = mathforge::destination(eye, std::atan2(east, north), std::hypot(north, east),
                                     mathforge::mean_earth);
        *eye.altitude_m += range * std::sin(elevation);
        attitude = mathforge::Quaternion::from_euler(0, -elevation, azimuth + pi);
    }
    const auto angles = attitude.to_euler();
    return {{eye.longitude_rad, eye.latitude_rad}, *eye.altitude_m, angles.z, angles.y,
            angles.x};
}
#endif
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
