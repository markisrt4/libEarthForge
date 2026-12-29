#include "../../src/backends/globe_eye.hpp"
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>

namespace {
using earthforge::detail::globe_eye_point;
constexpr double pi = std::numbers::pi;
// Independent WGS84 defining parameters, without MathForge's forward transform.
constexpr double a_m = 6378137.0;
constexpr double b_m = a_m * (1 - 1 / 298.257223563);

TEST(GlobeEye, EquatorAndSignedAntimeridian) {
    const auto east = globe_eye_point({0, a_m - 430, 0});
    EXPECT_DOUBLE_EQ(east.longitude_rad, pi / 2);
    EXPECT_DOUBLE_EQ(east.latitude_rad, 0);
    for (double sign : {-1.0, 1.0}) {
        const auto seam = globe_eye_point({-a_m, sign * 0.0, 0});
        EXPECT_DOUBLE_EQ(seam.longitude_rad, sign * pi);
        EXPECT_DOUBLE_EQ(seam.latitude_rad, 0);
    }
}

TEST(GlobeEye, ElevatedAndBelowEllipsoidAlongNormal) {
    // At 45 degrees the ellipse normal has equal horizontal and vertical components.
    const double scale_m = std::hypot(a_m, b_m);
    for (double sign : {-1.0, 1.0}) {
        for (double height_m : {-500.0, 0.0, 12000.0, 35786000.0}) {
            const double offset_m = height_m / std::numbers::sqrt2;
            const double p_m = a_m * a_m / scale_m + offset_m;
            const double z_m = b_m * b_m / scale_m + offset_m;
            const auto point = globe_eye_point({0, -p_m, sign * z_m});
            EXPECT_DOUBLE_EQ(point.longitude_rad, -pi / 2);
            EXPECT_NEAR(point.latitude_rad, sign * pi / 4, 2e-15);
        }
    }
}

TEST(GlobeEye, AxisAndNearAxisPreserveMeridian) {
    for (double sign : {-1.0, 1.0}) {
        const auto pole = globe_eye_point({0, 0, sign * b_m});
        EXPECT_DOUBLE_EQ(pole.latitude_rad, sign * pi / 2);
        EXPECT_DOUBLE_EQ(pole.longitude_rad, 0);
        for (double p_m : {9e-9, 1e-8, 1e-4}) {
            const auto point = globe_eye_point({0, sign * p_m, sign * (b_m + 100)});
            // First-order departure from the pole using its radius of curvature.
            const double angle = p_m / (a_m * a_m / b_m + 100);
            EXPECT_NEAR(point.latitude_rad, sign * (pi / 2 - angle), 3e-16);
            EXPECT_DOUBLE_EQ(point.longitude_rad, sign * pi / 2);
        }
    }
}

TEST(GlobeEye, InteriorRetainsFiniteEquatorialConvention) {
    // Inside MathForge's terrestrial domain cutoff, geodetic normals are ambiguous.
    const auto point = globe_eye_point({0, -1e-6, 0});
    EXPECT_DOUBLE_EQ(point.longitude_rad, -pi / 2);
    EXPECT_DOUBLE_EQ(point.latitude_rad, 0);
}
} // namespace
