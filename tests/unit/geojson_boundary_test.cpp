#include "../fixtures/boundary.hpp"
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/datasets/geojson_coordinates.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <numbers>
#include <stdexcept>
#include <utility>

using namespace earthforge;

using namespace earthforge::fixtures;
namespace {

bool rejected(BoundaryDocuments documents) {
    try {
        GeoJsonBoundaryProvider(std::move(documents)).load();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}
} // namespace

TEST(GeojsonBoundary, ImportsAndRejectsInvalidGeometry) {
    auto data = boundaries();
    GeoJsonBoundaryProvider provider(data);
    BoundaryLayer layer;
    auto decoded = provider.load();
    constexpr double pi = std::numbers::pi;
    Geography states({retain_states(data)});
    const auto first = states.containing({pi / 360, pi / 360}, 8);
    ASSERT_FALSE((first.size() != 1 || first.front().feature().attributes.at("GEOID") != "01" ||
                  states.containing({pi / 180, pi / 360}, 8).size() != 2 ||
                  !geographic_draws(states, {}, 8).empty()))
        << "case 50";
    // Preserve the exact source coordinates at ingress. The display layer must
    // then draw one meridian between opposite poles, never a world-wide diagonal.
    ASSERT_FALSE(
        (decoded.regions.at(0).paths != std::vector<Polyline>{{{-pi, pi / 2}, {pi, -pi / 2}}}))
        << "case 19";
    layer.replace(std::move(decoded));
    const auto& groups = layer.snapshot().regions;
    ASSERT_FALSE((groups.size() != 5 || layer.snapshot().attribution != data.attribution))
        << "case 1";
    ASSERT_FALSE((groups[0].kind != BoundaryKind::country ||
                  groups[0].paths != std::vector<Polyline>{{{-pi, pi / 2}, {-pi, -pi / 2}}}))
        << "case 2";
    ASSERT_FALSE((groups[1].kind != BoundaryKind::disputed || groups[1].paths.size() != 2))
        << "case 3";
    ASSERT_FALSE((groups[2].kind != BoundaryKind::state || groups[2].paths.size() != 49))
        << "case 4";
    ASSERT_FALSE((!groups[3].emphasized || groups[3].name != "Michigan" ||
                  groups[3].paths.size() != 1 || groups[3].paths.front().size() != 5))
        << "case 5";
    ASSERT_FALSE((groups[4].name != "Canadian province and territory boundaries" ||
                  groups[4].paths.front().back().latitude_rad <= pi / 3))
        << "case 6";
    data.emphasis.reset();
    ASSERT_FALSE((GeoJsonBoundaryProvider(data).load().regions.size() != 4)) << "case 7";
    data.emphasis = StateEmphasis{"99", "Unknown"};
    ASSERT_TRUE(rejected(data)) << "case 8";
    for (const auto* bad : {"91", "1e999", "true", "null", "NaN"}) {
        data = boundaries();
        data.countries.replace(data.countries.find("90"), 2, bad);
        ASSERT_TRUE(rejected(data)) << "case 9";
    }
    data = boundaries();
    data.states.replace(data.states.find("\"01\""), 4, "\"02\"");
    ASSERT_TRUE(rejected(data)) << "case 10";
    data = boundaries();
    data.provinces = R"({"type":"FeatureCollection","features":[]})";
    ASSERT_TRUE(rejected(data)) << "case 11";
    data = boundaries();
    data.attribution.clear();
    ASSERT_TRUE(rejected(data)) << "case 12";
    data = boundaries();
    data.states.replace(data.states.find("Polygon"), 7, "Point");
    ASSERT_TRUE(rejected(data)) << "case 13";
    data = boundaries();
    data.countries.insert(1, R"("crs":{"properties":{"name":"EPSG:3857"}},)");
    ASSERT_TRUE(rejected(data)) << "case 14";
    data = boundaries();
    data.states.replace(data.states.find("[0,0]]"), 6, "[0,1]]");
    ASSERT_TRUE(rejected(data)) << "case 15";
    data = boundaries();
    data.attribution.assign(241, 'X');
    ASSERT_TRUE(rejected(data)) << "case 16";
    data = boundaries();
    const auto root = std::filesystem::path(EARTHFORGE_FIXTURE_DIR);
    std::filesystem::create_directories(root);
    std::ofstream(root / "states.json") << data.states;
    std::ofstream(root / "countries.json") << data.countries;
    std::ofstream(root / "provinces.json") << data.provinces;
    Catalog catalog(root, {{"us", "Census", DatasetKind::boundaries, "states.json"},
                           {"world", "Natural Earth", DatasetKind::boundaries, "countries.json"},
                           {"ca", "Natural Earth", DatasetKind::boundaries, "provinces.json"},
                           {"style", "Example", DatasetKind::style, "states.json"}});
    GeoJsonBoundaryProvider local(
        read_boundary_documents(catalog, "us", "world", "ca", data.emphasis));
    const auto snapshot = local.load();
    ASSERT_FALSE((snapshot.attribution != "Census · Natural Earth" || snapshot.regions.size() != 5))
        << "case 17";
    ASSERT_THROW(read_boundary_documents(catalog, "style", "world", "ca"), std::invalid_argument)
        << "case 18";
    constexpr auto kind = DatasetKind::boundaries;
    Catalog bundled(EARTHFORGE_BOUNDARIES,
                    {{"states", "Census", kind, "us_state_boundaries.geojson"},
                     {"world", "Natural Earth", kind, "world_country_boundaries.geojson"},
                     {"ca", "Natural Earth", kind, "ca_province_territory_boundaries.geojson"}});
    GeoJsonBoundaryProvider offline(read_boundary_documents(bundled, "states", "world", "ca"));
    layer.replace(offline.load());
    ASSERT_FALSE((layer.snapshot().regions.size() != 4 ||
                  layer.snapshot().attribution != "Census · Natural Earth"))
        << "case 20";
}

TEST(GeojsonCoordinates, DecodesLongitudeFirstAndRejectsInvalidTracks) {
    const auto point = geojson::read_point({90, -45});
    EXPECT_DOUBLE_EQ(point.longitude_rad, std::numbers::pi / 2);
    EXPECT_DOUBLE_EQ(point.latitude_rad, -std::numbers::pi / 4);
    EXPECT_THROW(geojson::read_path({{0, 0}, {0, 91}}), std::invalid_argument);
    EXPECT_THROW(geojson::read_point({0, nullptr}), std::invalid_argument);
}
