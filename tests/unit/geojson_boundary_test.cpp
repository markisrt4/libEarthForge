#include "../fixtures/boundary.hpp"
#include "../failure.hpp"
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include <fstream>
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

int main() {
    auto data = boundaries();
    GeoJsonBoundaryProvider provider(data);
    BoundaryLayer layer;
    auto decoded = provider.load();
    constexpr double pi = std::numbers::pi;
    Geography states({retain_states(data)});
    const auto first = states.containing({pi / 360, pi / 360}, 8);
    if (first.size() != 1 || first.front().feature().attributes.at("GEOID") != "01" ||
        states.containing({pi / 180, pi / 360}, 8).size() != 2 ||
        !geographic_draws(states, {}, 8).empty())
        return test_failure(50);
    // Preserve the exact source coordinates at ingress. The display layer must
    // then draw one meridian between opposite poles, never a world-wide diagonal.
    if (decoded.regions.at(0).paths != std::vector<Polyline>{{{-pi, pi / 2}, {pi, -pi / 2}}})
        return earthforge::test_failure(19);
    layer.replace(std::move(decoded));
    const auto& groups = layer.snapshot().regions;
    if (groups.size() != 5 || layer.snapshot().attribution != data.attribution)
        return earthforge::test_failure(1);
    if (groups[0].kind != BoundaryKind::country ||
        groups[0].paths != std::vector<Polyline>{{{-pi, pi / 2}, {-pi, -pi / 2}}})
        return earthforge::test_failure(2);
    if (groups[1].kind != BoundaryKind::disputed || groups[1].paths.size() != 2)
        return earthforge::test_failure(3);
    if (groups[2].kind != BoundaryKind::state || groups[2].paths.size() != 49)
        return earthforge::test_failure(4);
    if (!groups[3].emphasized || groups[3].name != "Michigan" || groups[3].paths.size() != 1 ||
        groups[3].paths.front().size() != 5)
        return earthforge::test_failure(5);
    if (groups[4].name != "Canadian province and territory boundaries" ||
        groups[4].paths.front().back().latitude_rad <= pi / 3)
        return earthforge::test_failure(6);
    data.emphasis.reset();
    if (GeoJsonBoundaryProvider(data).load().regions.size() != 4)
        return earthforge::test_failure(7);
    data.emphasis = StateEmphasis{"99", "Unknown"};
    if (!rejected(data))
        return earthforge::test_failure(8);
    for (const auto* bad : {"91", "1e999", "true", "null", "NaN"}) {
        data = boundaries();
        data.countries.replace(data.countries.find("90"), 2, bad);
        if (!rejected(data))
            return earthforge::test_failure(9);
    }
    data = boundaries();
    data.states.replace(data.states.find("\"01\""), 4, "\"02\"");
    if (!rejected(data))
        return earthforge::test_failure(10);
    data = boundaries();
    data.provinces = R"({"type":"FeatureCollection","features":[]})";
    if (!rejected(data))
        return earthforge::test_failure(11);
    data = boundaries();
    data.attribution.clear();
    if (!rejected(data))
        return earthforge::test_failure(12);
    data = boundaries();
    data.states.replace(data.states.find("Polygon"), 7, "Point");
    if (!rejected(data))
        return earthforge::test_failure(13);
    data = boundaries();
    data.countries.insert(1, R"("crs":{"properties":{"name":"EPSG:3857"}},)");
    if (!rejected(data))
        return earthforge::test_failure(14);
    data = boundaries();
    data.states.replace(data.states.find("[0,0]]"), 6, "[0,1]]");
    if (!rejected(data))
        return earthforge::test_failure(15);
    data = boundaries();
    data.attribution.assign(241, 'X');
    if (!rejected(data))
        return earthforge::test_failure(16);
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
    if (snapshot.attribution != "Census · Natural Earth" || snapshot.regions.size() != 5)
        return earthforge::test_failure(17);
    try {
        read_boundary_documents(catalog, "style", "world", "ca");
        return earthforge::test_failure(18);
    } catch (const std::invalid_argument&) {
    }
    constexpr auto kind = DatasetKind::boundaries;
    Catalog bundled(EARTHFORGE_BOUNDARIES,
                    {{"states", "Census", kind, "us_state_boundaries.geojson"},
                     {"world", "Natural Earth", kind, "world_country_boundaries.geojson"},
                     {"ca", "Natural Earth", kind, "ca_province_territory_boundaries.geojson"}});
    GeoJsonBoundaryProvider offline(read_boundary_documents(bundled, "states", "world", "ca"));
    layer.replace(offline.load());
    if (layer.snapshot().regions.size() != 4 ||
        layer.snapshot().attribution != "Census · Natural Earth")
        return earthforge::test_failure(20);
}
