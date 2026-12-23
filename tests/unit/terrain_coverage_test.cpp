#include "earthforge/datasets/tile.hpp"
#include <gtest/gtest.h>
#include <numbers>
#include <random>
using earthforge::GeographicExtent;

static bool exhaustive(const GeographicExtent& coverage, const GeographicExtent& mesh) {
    const auto [w, s] = mesh.southwest;
    const auto [e, n] = mesh.northeast;
    for (int row = 0; row <= 32; ++row)
        for (int col = 0; col <= 32; ++col)
            if (coverage.contains({w + (e - w) * col / 32, n - (n - s) * row / 32}))
                return true;
    return false;
}
TEST(TerrainCoverage, MatchesExhaustiveGrid) {
    std::mt19937 engine(42);
    std::uniform_real_distribution<double> coord(-1, 1);
    for (const GeographicExtent mesh :
         {GeographicExtent{{-1, -1}, {1, 1}},
          GeographicExtent{{-std::numbers::pi, 0}, {0, std::numbers::pi / 2}}}) {
        for (int i = 0; i < 1000; ++i) {
            double x = coord(engine), y = coord(engine);
            const GeographicExtent coverage{{x, y}, {x + 0.04, y + 0.05}};
            ASSERT_EQ(coverage.covers_terrain_sample(mesh), exhaustive(coverage, mesh)) << i;
        }
    }
    const GeographicExtent sample{{0, 0}, {0, 0}};
    EXPECT_TRUE(sample.covers_terrain_sample({{-1, -1}, {1, 1}}));
}
