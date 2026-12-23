#include "scenario.hpp"
#include <gtest/gtest.h>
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
