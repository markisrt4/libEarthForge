#include "../fixtures/locations.hpp"
#include "../fixtures/terrain.hpp"
#include "earthforge/datasets/terrain_pack.hpp"
#include <cmath>
#include <fstream>
#include <gtest/gtest.h>
#include <numbers>

TEST(TerrainPack, DiscoversAndSamplesRelief) {
    namespace fs = std::filesystem;
    const fs::path root = EARTHFORGE_RELIEF_ROOT;
    earthforge::fixtures::write_terrain(root);
    auto unconverted = earthforge::open_terrain_pack(root, "sample");
    ASSERT_FALSE((unconverted->load({0, 0, 0}))) << "case 1";
    auto provider =
        earthforge::open_terrain_pack(root, "sample",
                                      [](std::string_view datum, earthforge::GeographicPoint,
                                         double value) -> std::optional<double> {
                                          if (datum != "orthometric")
                                              return {};
                                          return value + 2;
                                      });
    auto coarse = provider->load({0, 0, 0});
    ASSERT_FALSE((!coarse || coarse->attribution != "Test" ||
                  std::abs(coarse->content.elevations_m[544] - 17) > 1e-9))
        << "case 2";
    auto fine = provider->load({1, 0, 0});
    ASSERT_FALSE((!fine || fine->content.elevations_m.front() != 44)) << "case 3";
    for (const auto& site : earthforge::fixtures::locations()) {
        const auto tile = provider->load(site.key);
        if (!tile || tile->content.elevations_m.size() != 33 * 33 ||
            std::abs(tile->content.elevations_m[544] - 44) > 1e-9) {
            std::cerr << site.id << '\n';
            FAIL() << "case 12";
        }
    }
    std::stop_source cancelled;
    cancelled.request_stop();
    ASSERT_FALSE((provider->load({1, 0, 0}, cancelled.get_token()))) << "case 4";

    using earthforge::approximate_relief_height;
    constexpr std::string_view unresolved =
        "USGS 3DEP source datum unresolved; relative relief, not ellipsoid heights";
    constexpr std::string_view navd = "North American Vertical Datum of 1988 (NAVD 88)";
    ASSERT_FALSE((approximate_relief_height(unresolved, {}, 300) != 300 ||
                  approximate_relief_height(navd, {}, 120) != 120 ||
                  approximate_relief_height("unknown", {}, 120)))
        << "case 9";

    const auto regional = root / "regional";
    for (const auto* name : {"west-terrain-active", "east-terrain-active"}) {
        const auto pack = regional / "map-packs" / name;
        fs::create_directories(pack);
        const bool west = std::string_view(name).starts_with("west");
        std::ofstream(pack / "manifest.json")
            << R"({"schema":1,"attribution":")" << (west ? "West" : "East") << R"(","bounds_deg":)"
            << (west ? "[-2,0,0,2]" : "[0,0,2,2]") << "}";
        std::ofstream(pack / "terrain.json")
            << R"({"vertical_datum":"WGS84 ellipsoid","width":2,"height":2,"heights_m":)"
            << (west ? "[100,120,60,80]" : "[120,140,80,100]") << "}";
    }
    constexpr double rad = std::numbers::pi / 180;
    auto mosaic = earthforge::discover_terrain(regional);
    const earthforge::GeographicExtent across{{-rad, 0}, {rad, 2 * rad}};
    auto merged = mosaic->load_extent(across, 8);
    ASSERT_FALSE((!merged || merged->attribution != "East | West" ||
                  merged->content.columns != 33 || merged->content.rows != 33))
        << "case 5";
    const auto& h = merged->content.elevations_m;
    ASSERT_FALSE((std::abs(h.front() - 110) > 1e-8 || std::abs(h[32] - 130) > 1e-8 ||
                  std::abs(h[544] - 100) > 1e-8 || std::abs(h.back() - 90) > 1e-8))
        << "case 6";
    ASSERT_FALSE((mosaic->load_extent({{-3 * rad, 0}, {rad, 2 * rad}}, 8) ||
                  mosaic->load_extent(across, 8, cancelled.get_token())))
        << "case 7";
    const earthforge::GeographicExtent partial_extent{{-3 * rad, 0}, {rad, 2 * rad}};
    const auto partial = mosaic->load_partial_extent(partial_extent, 8);
    ASSERT_TRUE(partial);
    EXPECT_EQ(partial->content.valid.size(), 1089u);
    EXPECT_FALSE(partial->content.valid.front());
    EXPECT_TRUE(partial->content.valid[32]);
    EXPECT_NEAR(partial->content.grid.elevations_m[32], 130.0, 1e-8);
    EXPECT_FALSE(mosaic->load_partial_extent({{3 * rad, 0}, {4 * rad, rad}}, 8));
    EXPECT_FALSE(mosaic->load_partial_extent(across, 8, cancelled.get_token()));
    ASSERT_FALSE((mosaic->source_attribution() != "East | West")) << "case 8";
    // Different tile reference heights must not introduce an artificial seam.
    for (const auto* name : {"west-terrain-active", "east-terrain-active"}) {
        const bool west = std::string_view(name).starts_with("west");
        std::ofstream(regional / "map-packs" / name / "terrain.json")
            << R"({"vertical_datum":")" << (west ? unresolved : navd)
            << R"(","width":2,"height":2,"reference_height_m":)" << (west ? 100 : 140)
            << R"(,"heights_m":)" << (west ? "[100,120,60,80]" : "[120,140,80,100]") << "}";
    }
    auto strict = earthforge::discover_terrain(regional);
    ASSERT_FALSE((strict->load_extent(across, 8))) << "case 10";
    EXPECT_FALSE(strict->load_partial_extent(across, 8));
    auto visual = earthforge::discover_terrain(regional, approximate_relief_height);
    auto relief = visual->load_extent(across, 8);
    ASSERT_FALSE((!relief || relief->content.elevations_m != h)) << "case 11";
}
