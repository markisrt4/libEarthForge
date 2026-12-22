#include "../failure.hpp"
#include "earthforge/datasets/terrain_pack.hpp"
#include <cmath>
#include <fstream>
#include <numbers>

int main() {
    namespace fs = std::filesystem;
    const fs::path root = "fixtures/relief";
    fs::create_directories(root / "base");
    fs::create_directories(root / "fine");
    std::ofstream(root / "manifest.json")
        << R"({"schema":3,"layers":["terrain"],"attribution":"Test","tiles":[
 {"path":"base","bounds_deg":[-180,-90,180,90]},
 {"path":"fine","minimum_zoom":1,"detail_level":2,"bounds_deg":[-180,-90,180,90]}]})";
    std::ofstream(root / "base/terrain.json")
        << R"({"vertical_datum":"orthometric","width":2,"height":2,"heights_m":[0,10,20,30]})";
    std::ofstream(root / "fine/terrain.json")
        << R"({"vertical_datum":"WGS84 ellipsoid","width":2,"height":2,"heights_m":[44,44,44,44]})";
    auto unconverted = earthforge::open_terrain_pack(root, "sample");
    if (unconverted->load({0, 0, 0}))
        return earthforge::test_failure(1);
    auto provider =
        earthforge::open_terrain_pack(root, "sample",
                                      [](std::string_view datum, earthforge::GeographicPoint,
                                         double value) -> std::optional<double> {
                                          if (datum != "orthometric")
                                              return {};
                                          return value + 2;
                                      });
    auto coarse = provider->load({0, 0, 0});
    if (!coarse || coarse->attribution != "Test" ||
        std::abs(coarse->content.elevations_m[544] - 17) > 1e-9)
        return earthforge::test_failure(2);
    auto fine = provider->load({1, 0, 0});
    if (!fine || fine->content.elevations_m.front() != 44)
        return earthforge::test_failure(3);
    std::stop_source cancelled;
    cancelled.request_stop();
    if (provider->load({1, 0, 0}, cancelled.get_token()))
        return earthforge::test_failure(4);

    using earthforge::approximate_relief_height;
    constexpr std::string_view unresolved =
        "USGS 3DEP source datum unresolved; relative relief, not ellipsoid heights";
    constexpr std::string_view navd = "North American Vertical Datum of 1988 (NAVD 88)";
    if (approximate_relief_height(unresolved, {}, 300) != 300 ||
        approximate_relief_height(navd, {}, 120) != 120 ||
        approximate_relief_height("unknown", {}, 120))
        return earthforge::test_failure(9);

    const auto regional = root / "regional";
    for (const auto* name : {"west-terrain-active", "east-terrain-active"}) {
        const auto pack = regional / "map-packs" / name;
        fs::create_directories(pack);
        const bool west = std::string_view(name).starts_with("west");
        std::ofstream(pack / "manifest.json")
            << R"({"schema":1,"attribution":")" << (west ? "West" : "East")
            << R"(","bounds_deg":)" << (west ? "[-2,0,0,2]" : "[0,0,2,2]") << "}";
        std::ofstream(pack / "terrain.json")
            << R"({"vertical_datum":"WGS84 ellipsoid","width":2,"height":2,"heights_m":)"
            << (west ? "[100,120,60,80]" : "[120,140,80,100]") << "}";
    }
    constexpr double rad = std::numbers::pi / 180;
    auto mosaic = earthforge::discover_terrain(regional);
    const earthforge::GeographicExtent across{{-rad, 0}, {rad, 2 * rad}};
    auto merged = mosaic->load_extent(across, 8);
    if (!merged || merged->attribution != "East | West" ||
        merged->content.columns != 33 || merged->content.rows != 33)
        return earthforge::test_failure(5);
    const auto& h = merged->content.elevations_m;
    if (std::abs(h.front() - 110) > 1e-8 || std::abs(h[32] - 130) > 1e-8 ||
        std::abs(h[544] - 100) > 1e-8 || std::abs(h.back() - 90) > 1e-8)
        return earthforge::test_failure(6);
    if (mosaic->load_extent({{-3 * rad, 0}, {rad, 2 * rad}}, 8) ||
        mosaic->load_extent(across, 8, cancelled.get_token()))
        return earthforge::test_failure(7);
    if (mosaic->source_attribution() != "East | West")
        return earthforge::test_failure(8);
    // Different tile reference heights must not introduce an artificial seam.
    for (const auto* name : {"west-terrain-active", "east-terrain-active"}) {
        const bool west = std::string_view(name).starts_with("west");
        std::ofstream(regional / "map-packs" / name / "terrain.json")
            << R"({"vertical_datum":")" << (west ? unresolved : navd)
            << R"(","width":2,"height":2,"reference_height_m":)"
            << (west ? 100 : 140) << R"(,"heights_m":)"
            << (west ? "[100,120,60,80]" : "[120,140,80,100]") << "}";
    }
    auto strict = earthforge::discover_terrain(regional);
    if (strict->load_extent(across, 8))
        return earthforge::test_failure(10);
    auto visual = earthforge::discover_terrain(regional, approximate_relief_height);
    auto relief = visual->load_extent(across, 8);
    if (!relief || relief->content.elevations_m != h)
        return earthforge::test_failure(11);

}
