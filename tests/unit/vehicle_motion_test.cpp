// ORC component_test/vehicle_motion_cli.cpp cases, docs/OpenRoadCode-LICENSE.
#include "../fixtures/motion.hpp"
#include "earthforge/scene/vehicle_motion.hpp"
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace earthforge;
namespace {
/** @brief In-memory map camera for follow regression cases. */
struct Camera final : CameraIf {
    MapCamera pose{{}, 14, 1, 0.5}; ///< Last accepted camera pose.
    MapCamera view() const override { return pose; }
    bool apply_view(const MapCamera& request) override {
        pose = request;
        return true;
    }
};
} // namespace
TEST(VehicleMotion, TrajectoryAndHeading) {
    constexpr double pi = std::numbers::pi;
    auto math = native_motion_math();
    const auto native = native_motion_math();
    for (const auto& row : fixtures::motion) {
        VehicleMotion replay(native);
        replay.update({{row.longitude_rad, 0}, {}}, row.course_rad, row.speed_m_s, true, 0);
        const auto frame = replay.sample(row.time_s);
        if (!frame || frame->heading_rad || replay.degraded() ||
            std::abs(frame->position.longitude_rad - row.expected_longitude_rad) > 1e-12 ||
            std::abs(frame->position.latitude_rad) > 1e-12) {
            std::cerr << row.id << '\n';
            FAIL() << "case 22";
        }
        Camera tracking;
        VehicleFollow active;
        active.set_enabled(true);
        ASSERT_FALSE((!active.apply(tracking, *frame) || tracking.pose.center != frame->position ||
                      tracking.pose.pitch_rad != 0.5 || tracking.pose.bearing_rad != 1))
            << "case 24";
    }
    VehicleMotion turning(native);
    turning.update({{}, 2 * pi - 0.1}, {}, {}, true, 0);
    turning.update({{}, 0.1}, {}, {}, true, 1);
    const auto wrapped = turning.sample(1.25);
    // One time constant along the short arc across north.
    ASSERT_FALSE((!wrapped || !wrapped->heading_rad ||
                  std::abs(*wrapped->heading_rad - 0.02642411176571154) > 1e-12))
        << "case 23";
    const GeographicPoint start{3.14159, 0.7};
    const auto end = native.destination(start, pi / 2, 100);
    ASSERT_FALSE((!valid_point(end) || end.longitude_rad >= 0 ||
                  std::abs(native.distance_m(start, end) - 100) > 1e-6))
        << "case 20";
    ASSERT_FALSE((std::abs(native.distance_m({}, {pi, 0}) - pi * 6378137.0) > 1e-6)) << "case 21";
    VehicleMotion moving(math);
    ASSERT_FALSE((moving.sample(0))) << "case 1";
    moving.update({{}, 2 * pi - 0.01}, pi / 2, 10, true, 0);
    double previous = 0;
    for (int i = 1; i <= 60; ++i) {
        const auto frame = moving.sample(i / 60.0);
        ASSERT_FALSE((!frame || frame->position.longitude_rad <= previous)) << "case 2";
        previous = frame->position.longitude_rad;
    }
    moving.update({{10.0 / 6378137, 0}, 0.01}, pi / 2, 10, true, 1);
    ASSERT_FALSE((moving.sample(1)->position.longitude_rad != previous ||
                  *moving.sample(1.1)->heading_rad <= 2 * pi - 0.01))
        << "case 3";
    auto expired = moving.sample(2.5);
    ASSERT_FALSE((moving.sample(100) != expired)) << "case 4";
    moving.update({{0.01, 0}, {}}, {}, {}, true, 101);
    ASSERT_FALSE(
        (moving.sample(101)->heading_rad || moving.sample(101)->position.longitude_rad != 0.01))
        << "case 5";
    moving.update({{pi - 0.000001, 0}, {}}, pi / 2, 30, true, 102);
    ASSERT_FALSE((moving.sample(103)->position.longitude_rad > -3)) << "case 6";
    moving.update({{}, {}}, pi / 2, 30, false, 104);
    ASSERT_FALSE((moving.sample(105)->position != GeographicPoint{})) << "case 7";
    ASSERT_THROW(moving.update({{}, {}}, {}, std::numeric_limits<double>::infinity(), true, 106),
                 std::invalid_argument)
        << "case 8";
    Camera camera;
    VehicleFollow follow;
    follow.camera_update(true);
    ASSERT_FALSE((!follow.apply(camera, *expired) || camera.pose.center != expired->position ||
                  camera.pose.zoom_level != 14 || camera.pose.bearing_rad != 1))
        << "case 9";
    follow.suspend();
    follow.camera_update(true);
    ASSERT_FALSE((follow.enabled())) << "case 10";
    follow.set_enabled(true);
    ASSERT_TRUE(follow.enabled()) << "case 11";
    follow.camera_update(false);
    follow.camera_update(true);
    ASSERT_FALSE((follow.enabled())) << "case 12";
    VehicleMotion slow(math);
    slow.update({{}, {}}, pi / 2, 1.499, true, 0);
    ASSERT_FALSE((slow.sample(1)->position != GeographicPoint{})) << "case 13";
    slow.update({{}, {}}, pi / 2, 1.5, true, 1);
    ASSERT_FALSE((slow.sample(2)->position.longitude_rad <= 0)) << "case 14";
    VehicleMotion threshold(
        {[](GeographicPoint, GeographicPoint) { return 75.0; }, math.destination});
    threshold.update({{}, {}}, {}, {}, true, 0);
    threshold.update({{0.1, 0}, {}}, {}, {}, true, 1);
    ASSERT_FALSE((threshold.sample(1)->position.longitude_rad != 0.1)) << "case 15";
    ASSERT_THROW(threshold.sample(0), std::invalid_argument) << "case 16";
    const auto east = math.destination({}, pi / 2, 100);
    ASSERT_FALSE((std::abs(east.longitude_rad - 100.0 / 6378137.0) > 1e-12 ||
                  std::abs(math.distance_m({}, east) - 100) > 1e-6))
        << "case 17";
}

TEST(VehicleMotion, NativeGeodesyEdges) {
    constexpr double pi = std::numbers::pi;
    constexpr double radius = 6378137.0;
    const auto math = native_motion_math();
    for (double seam : {-pi, pi}) {
        const GeographicPoint point{seam, 0.7};
        EXPECT_EQ(math.destination(point, 0, 0), point);
        const auto north = math.destination(point, 0, 100);
        EXPECT_DOUBLE_EQ(north.longitude_rad, seam);
        EXPECT_NEAR(north.latitude_rad, 0.7 + 100 / radius, 1e-12);
    }
    EXPECT_NEAR(math.distance_m({pi, 0}, {-pi, 0}), 0, 1e-6);
    EXPECT_NEAR(math.distance_m({}, {pi, 0}), pi * radius, 1e-6);
    for (double sign : {-1.0, 1.0}) {
        const GeographicPoint start{sign * (pi - 1e-6), 0};
        const auto end = math.destination(start, sign * pi / 2, 100);
        EXPECT_TRUE(valid_point(end));
        EXPECT_LT(sign * end.longitude_rad, 0);
        EXPECT_NEAR(math.distance_m(start, end), 100, 1e-6);
        const GeographicPoint pole{0, sign * pi / 2};
        const auto away = math.destination(pole, pi / 2, 1000);
        EXPECT_TRUE(valid_point(away));
        EXPECT_NEAR(away.latitude_rad, sign * (pi / 2 - 1000 / radius), 1e-9);
    }
    const GeographicPoint start{0.3, 0.7};
    const auto expected = math.destination(start, 0.5, 100);
    const auto wrapped = math.destination(start, 0.5 + 20 * pi, 100 + 20 * pi * radius);
    EXPECT_NEAR(wrapped.latitude_rad, expected.latitude_rad, 1e-12);
    EXPECT_NEAR(wrapped.longitude_rad, expected.longitude_rad, 1e-12);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (const GeographicPoint invalid : {GeographicPoint{nan, 0},
                                          GeographicPoint{0, inf},
                                          GeographicPoint{0, pi}}) {
        EXPECT_THROW(math.distance_m(start, invalid), std::invalid_argument);
        EXPECT_THROW(math.destination(invalid, 0, 100), std::invalid_argument);
    }
    EXPECT_THROW(math.destination(start, nan, 100), std::invalid_argument);
    EXPECT_THROW(math.destination(start, 0, inf), std::invalid_argument);
    EXPECT_THROW(math.destination(start, 0, -1), std::invalid_argument);
}

TEST(VehicleMotion, SeamAndHalfTurnResponse) {
    constexpr double pi = std::numbers::pi;
    const auto math = native_motion_math();
    const double alpha = -std::expm1(-1.0);
    for (double sign : {-1.0, 1.0}) {
        const GeographicPoint seam{sign * pi, 0};
        EXPECT_EQ(math.destination(seam, pi / 2, 0), seam);
        VehicleMotion motion(math);
        const double initial = sign > 0 ? 0 : pi;
        motion.update({{sign * (pi - 1e-6), 0}, initial}, {}, {}, true, 0);
        motion.update({{-sign * (pi - 1e-6), 1e-6}, initial + sign * pi}, {}, {}, true, 0);
        const auto sample = motion.sample(0.25);
        ASSERT_TRUE(sample && sample->heading_rad);
        EXPECT_NEAR(*sample->heading_rad, initial + sign * pi * alpha, 1e-14);
        EXPECT_NEAR(sample->position.latitude_rad, alpha * 1e-6, 1e-20);
        EXPECT_NEAR(sample->position.longitude_rad, sign * (-pi + (2 * alpha - 1) * 1e-6), 1e-14);
        EXPECT_EQ(motion.sample(0.25)->position, sample->position);
    }
}

TEST(VehicleMotion, SmoothsAcrossSeamWithDirectedHeadingHalfTurns) {
    constexpr double pi = std::numbers::pi;
    constexpr double offset = 1e-6;
    const double alpha = 1 - std::exp(-1.0);
    for (double sign : {-1.0, 1.0}) {
        VehicleMotion motion(native_motion_math());
        const double heading = sign > 0 ? pi / 2 : 3 * pi / 2;
        const double start = sign * (pi - offset);
        motion.update({{start, 0}, heading}, {}, {}, true, 0);
        motion.update({{-start, 0}, heading + sign * pi}, {}, {}, true, 0);
        const auto frame = motion.sample(0.25);
        ASSERT_TRUE(frame && frame->heading_rad);
        EXPECT_NEAR(*frame->heading_rad, heading + sign * pi * alpha, 1e-14);
        EXPECT_NEAR(frame->position.longitude_rad, sign * (-pi + (2 * alpha - 1) * offset),
                    1e-14);
    }
}
