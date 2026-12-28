// SPDX-License-Identifier: MIT
#include "earthforge/camera/flight_camera.hpp"
#include <mathforge/geometry/quaternion.hpp>
#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace earthforge;
namespace {
constexpr double pi = std::numbers::pi;
void compare(const FlightView& native, const FlightView& legacy) {
    EXPECT_NEAR(native.eye.latitude_rad, legacy.eye.latitude_rad, 1e-9);
    EXPECT_NEAR(std::remainder(native.eye.longitude_rad - legacy.eye.longitude_rad, 2 * pi),
                0, 1e-9);
    EXPECT_NEAR(native.altitude_m, legacy.altitude_m, 1e-6);
    const auto a = mathforge::Quaternion::from_euler(native.roll_rad, native.pitch_rad,
                                                     native.heading_rad);
    const auto b = mathforge::Quaternion::from_euler(legacy.roll_rad, legacy.pitch_rad,
                                                     legacy.heading_rad);
    for (const auto axis : {mathforge::Vector3{1, 0, 0}, mathforge::Vector3{0, 1, 0},
                            mathforge::Vector3{0, 0, 1}}) {
        const auto x = a.rotate(axis);
        const auto y = b.rotate(axis);
        EXPECT_NEAR(x.x, y.x, 1e-8);
        EXPECT_NEAR(x.y, y.y, 1e-8);
        EXPECT_NEAR(x.z, y.z, 1e-8);
    }
}
} // namespace
TEST(NativeFlightMath, AttitudeAndPeriodicity) {
    Aircraft plane{};
    plane.altitude = AircraftAltitude{1000, AltitudeReference::ellipsoid};
    plane.roll_rad = 0.2;
    for (const auto position : {GeographicPoint{0, 0}, GeographicPoint{pi - 1e-6, 0.7},
                                GeographicPoint{-pi + 1e-6, -0.7},
                                GeographicPoint{0.4, pi / 2 - 1e-5},
                                GeographicPoint{-0.4, -pi / 2 + 1e-5}}) {
        plane.position = position;
        for (double heading : {0.0, pi / 2, -pi, 2 * pi - 0.01}) {
            plane.heading_rad = heading;
            for (double pitch : {0.1, pi / 2, -pi / 2}) {
                plane.pitch_rad = pitch;
                SCOPED_TRACE(heading);
                SCOPED_TRACE(pitch);
                compare(native_flight_view(plane, FlightMode::cockpit, 0),
                        FlightView{plane.position, 1000, heading, pitch, 0.2});
            }
            plane.course_rad = heading + 0.3;
            for (auto mode : {FlightMode::chase, FlightMode::orbit}) {
                for (double elapsed : {0.0, 8.0, 16.0, 24.0, 32.0, 1000000.0}) {
                    const auto view = native_flight_view(plane, mode, elapsed);
                    EXPECT_TRUE(valid_point(view.eye));
                    EXPECT_TRUE(std::isfinite(view.altitude_m));
                }
                compare(native_flight_view(plane, mode, 0),
                        native_flight_view(plane, mode, 32));
            }
            plane.course_rad.reset();
            plane.course_rad = heading;
            const auto explicit_course = native_flight_view(plane, FlightMode::chase, 0);
            plane.course_rad.reset();
            compare(native_flight_view(plane, FlightMode::chase, 0), explicit_course);
        }
    }
}
TEST(NativeFlightMath, InvalidNativeInputs) {
    Aircraft plane{};
    EXPECT_THROW(native_flight_view(plane, FlightMode::chase, 0), std::invalid_argument);
    plane.altitude = AircraftAltitude{1000, AltitudeReference::ellipsoid};
    EXPECT_THROW(native_flight_view(plane, FlightMode::chase, 0), std::invalid_argument);
    EXPECT_THROW(native_flight_view(plane, FlightMode::cockpit, 0), std::invalid_argument);
    plane.heading_rad = 0;
    EXPECT_THROW(native_flight_view(plane, FlightMode::orbit, -1), std::invalid_argument);
    EXPECT_THROW(native_flight_view(plane, FlightMode::orbit,
                                    std::numeric_limits<double>::infinity()),
                 std::invalid_argument);
    EXPECT_THROW(native_flight_view(plane, static_cast<FlightMode>(99), 0),
                 std::invalid_argument);
    plane.position.latitude_rad = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(native_flight_view(plane, FlightMode::chase, 0), std::invalid_argument);
}
