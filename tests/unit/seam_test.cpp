#include <gtest/gtest.h>
#include "earthforge/datasets/tile.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include "earthforge/layers/boundary_geometry_builder.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace earthforge;
TEST(Seam, PreservesIncidentMeridians) {
    constexpr double pi = std::numbers::pi;
    for (double sign : {-1.0, 1.0}) {
        const double seam = sign * pi, pole = sign * pi / 2;
        const GeographicPoint a{seam, 0}, b{-seam, 0}, c{seam, 0.3};
        if (!split_antimeridian(Polyline{a, b}).empty()) {
            std::cerr << "Equivalent seam endpoints formed a line\n";
            FAIL() << "case 1";
        }
        const auto vertical = split_antimeridian(Polyline{a, {-seam, 0.3}});
        if (vertical != std::vector<Polyline>{{a, c}}) {
            std::cerr << "A meridional segment changed seam side\n";
            FAIL() << "case 2";
        }
        const auto shared = build_boundary_paths(
            {{{a, c, {sign * 3, 0}, b}}, {{b, {-seam, 0.3}, {-sign * 3, 0}, a}}},
            BoundaryEdges::shared);
        if (shared.size() != 1 || shared.front().size() != 2) {
            std::cerr << "Equivalent ring closures or shared seam edge lost\n";
            FAIL() << "case 3";
        }
        const auto legs = split_antimeridian(Polyline{{3, 0}, {0, pole}, {-1, pole}, {-3, 0}});
        if (legs != std::vector<Polyline>{{{3, 0}, {3, pole}}, {{-3, pole}, {-3, 0}}}) {
            std::cerr << "Pole created a spurious cross-map segment\n";
            FAIL() << "case 4";
        }
        const auto outgoing = split_antimeridian(Polyline{{0, pole}, a});
        if (outgoing != std::vector<Polyline>{{{seam, pole}, a}}) {
            std::cerr << "Pole departure lost its incident seam meridian\n";
            FAIL() << "case 7";
        }
        const GeographicExtent extent{{0, -pi / 2}, {1, pi / 2}};
        ASSERT_TRUE(extent.contains({-2, pole})) << "case 5";
        const auto near = std::nextafter(pi, 0.0);
        const auto cut = split_antimeridian(Polyline{{near, 0}, {-near, 1}});
        ASSERT_FALSE((cut.size() != 2 || cut.front().back().latitude_rad != 0.5)) << "case 6";
    }
}
