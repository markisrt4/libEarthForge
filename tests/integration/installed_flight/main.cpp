// SPDX-License-Identifier: MIT
#include <earthforge/camera/flight_camera.hpp>
#include <cmath>
#include <iostream>
#include <numbers>

int main() {
    using namespace earthforge;
    constexpr double pi = std::numbers::pi;
    Aircraft plane{};
    plane.icao = "ABC123";
    plane.position = {0, 0};
    plane.altitude = AircraftAltitude{1200, AltitudeReference::ellipsoid};
    plane.heading_rad = plane.course_rad = pi / 2;
    plane.pitch_rad = 0.1;
    plane.roll_rad = -0.2;
    const auto near = [](double a, double b, double tolerance = 1e-8) {
        return std::isfinite(a) && std::abs(a - b) <= tolerance;
    };
    const auto cockpit = native_flight_view(plane, FlightMode::cockpit, 0);
    if (!near(cockpit.eye.longitude_rad, 0) || !near(cockpit.eye.latitude_rad, 0) ||
        !near(cockpit.altitude_m, 1200) || !near(cockpit.heading_rad, pi / 2) ||
        !near(cockpit.pitch_rad, 0.1) || !near(cockpit.roll_rad, -0.2))
        return 1;
    const auto chase = native_flight_view(plane, FlightMode::chase, 0);
    if (!near(chase.eye.longitude_rad, -180 * std::cos(0.22) / 6371008.8) ||
        !near(chase.eye.latitude_rad, 0) ||
        !near(chase.altitude_m, 1200 + 180 * std::sin(0.22)) ||
        !near(chase.heading_rad, pi / 2) || !near(chase.pitch_rad, -0.22) ||
        !near(chase.roll_rad, 0))
        return 2;
    const auto orbit = native_flight_view(plane, FlightMode::orbit, 8);
    if (!near(orbit.eye.longitude_rad, 0) ||
        !near(orbit.eye.latitude_rad, 430 / 6371008.8) ||
        !near(orbit.altitude_m, 1515) ||
        !near(std::abs(orbit.heading_rad), pi) ||
        !near(orbit.pitch_rad, -std::atan2(315.0, 430.0)) || !near(orbit.roll_rad, 0))
        return 3;
    std::cout << "PASS installed EarthForge native cockpit, chase and orbit\n";
}
