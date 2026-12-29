#include "scenario.hpp"
#include <cmath>
#include <mathforge/core/angles.hpp>
#include <numbers>
#include <sstream>
#include <stdexcept>

namespace earthforge {
std::vector<RecordedFrame> read_scenario(std::istream& input) {
    std::vector<RecordedFrame> frames;
    Overlays validator;
    std::string line;
    for (unsigned number = 1; std::getline(input, line); ++number) {
        if (line.empty() || line.front() == '#')
            continue;
        std::istringstream row(line);
        RecordedFrame frame{};
        auto& v = frame.vehicle;
        auto& p = frame.plane;
        p.icao = "ABC123";
        p.callsign = "EF1";
        double heading, altitude, yaw, pitch, roll;
        std::string extra;
        try {
            if (!(row >> v.position.longitude_rad >> v.position.latitude_rad >> heading >>
                  p.position.longitude_rad >> p.position.latitude_rad >> altitude >> yaw >> pitch >>
                  roll) ||
                row >> extra)
                throw std::invalid_argument("expected nine SI values");
            v.heading_rad = heading;
            p.altitude = AircraftAltitude{altitude, AltitudeReference::ellipsoid};
            p.heading_rad = yaw;
            p.course_rad = yaw;
            p.pitch_rad = pitch;
            p.roll_rad = roll;
            validator.update_vehicle(v);
            validator.update_aircraft({p});
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument("Scenario line " + std::to_string(number) + ": " +
                                        error.what());
        }
        frames.push_back(std::move(frame));
    }
    if (frames.empty() || !input.eof())
        throw std::invalid_argument("Empty or unreadable scenario");
    return frames;
}
std::vector<RecordedFrame> relative_scenario(GeographicPoint origin) {
    constexpr double pi = std::numbers::pi;
    if (!std::isfinite(origin.latitude_rad) || !std::isfinite(origin.longitude_rad) ||
        std::abs(origin.latitude_rad) > 85 * pi / 180 || std::abs(origin.longitude_rad) > pi)
        throw std::invalid_argument("Invalid relative scenario origin");
    const auto math = native_motion_math();
    constexpr double omega = 2 * pi / 60;
    constexpr double ground_radius = 15 / omega;
    constexpr double air_radius = 75 / omega;
    const auto ground_center = math.destination(origin, pi, ground_radius);
    std::vector<RecordedFrame> frames;
    frames.reserve(3600);
    for (int i = 0; i < 3600; ++i) {
        const double angle = omega * i / 60;
        const double heading = mathforge::remainder_angle(angle + pi / 2);
        RecordedFrame frame{};
        frame.vehicle = {math.destination(ground_center, angle, ground_radius), heading};
        auto& plane = frame.plane;
        plane.icao = "ABC123";
        plane.callsign = "EF1";
        plane.position = math.destination(origin, angle, air_radius);
        plane.heading_rad = plane.course_rad = heading;
        plane.pitch_rad = 5 * pi / 180 * std::sin(angle);
        plane.roll_rad = 20 * pi / 180 * std::cos(angle);
        plane.altitude = AircraftAltitude{1200 + 50 * std::sin(angle),
                                          AltitudeReference::ellipsoid};
        frames.push_back(std::move(frame));
    }
    return frames;
}
} // namespace earthforge
