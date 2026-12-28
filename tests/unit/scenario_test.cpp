#include "scenario.hpp"
#include <gtest/gtest.h>
#include <cmath>
#include <numbers>
#include <sstream>

TEST(Scenario, ReadsRoute) {
    std::istringstream data("# route\n-3 0 0 1 0 1000 2 0 0\n3 0 1 2 0 999 1 0.1 -0.2\n");
    const auto frames = earthforge::read_scenario(data);
    ASSERT_FALSE((frames.size() != 2 || frames.back().plane.roll_rad != -0.2 ||
                  frames.front().plane.altitude->altitude_m != 1000 ||
                  frames.back().vehicle.heading_rad != 1))
        << "case 1";
}

/// Parameterized tests for malformed recorded routes.
class InvalidScenario : public testing::TestWithParam<const char*> {};
TEST_P(InvalidScenario, RejectsMalformedRoute) {
    std::istringstream invalid(GetParam());
    EXPECT_THROW(earthforge::read_scenario(invalid), std::invalid_argument);
}
INSTANTIATE_TEST_SUITE_P(Routes, InvalidScenario,
                         testing::Values("", "0 0", "4 0 0 0 0 0 0 0 0", "0 0 0 0 0 nan 0 0 0",
                                         "0 0 0 0 0 0 0 0 0 junk"));

TEST(Scenario, RelativeLoop) {
    using namespace earthforge;
    constexpr double pi = std::numbers::pi;
    const GeographicPoint origin{pi - 0.00001, 0.7};
    const auto math = native_motion_math();
    const auto frames = relative_scenario(origin);
    ASSERT_EQ(frames.size(), 3600u);
    EXPECT_LT(math.distance_m(origin, frames.front().vehicle.position), 0.001);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& a = frames[i];
        const auto& b = frames[(i + 1) % frames.size()];
        EXPECT_NEAR(math.distance_m(origin, a.plane.position), 75 * 60 / (2 * pi), 0.001);
        EXPECT_NEAR(math.distance_m(a.vehicle.position, b.vehicle.position), 0.25, 0.001);
        EXPECT_NEAR(math.distance_m(a.plane.position, b.plane.position), 1.25, 0.001);
        ASSERT_TRUE(a.plane.altitude && a.plane.pitch_rad && a.plane.roll_rad);
        EXPECT_GE(a.plane.altitude->altitude_m, 1150);
        EXPECT_LE(a.plane.altitude->altitude_m, 1250);
        EXPECT_LE(std::abs(*a.plane.pitch_rad), 5 * pi / 180);
        EXPECT_LE(std::abs(*a.plane.roll_rad), 20 * pi / 180);
    }
}

TEST(Scenario, RejectsInvalidRelativeOrigin) {
    EXPECT_THROW(earthforge::relative_scenario({0, 2}), std::invalid_argument);
    EXPECT_THROW(earthforge::relative_scenario({4, 0}), std::invalid_argument);
}
