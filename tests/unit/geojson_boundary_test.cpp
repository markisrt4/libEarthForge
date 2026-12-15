#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include <numbers>
#include <fstream>
#include <stdexcept>
#include <utility>

using namespace earthforge;

namespace {
BoundaryDocuments fixture() {
    // Adjacent unit squares with 49 distinct shared vertical edges.
    std::string states = R"({"type":"FeatureCollection","features":[)";
    int x = 0;
    for (int id = 1; id <= 56; ++id) {
        if (id == 3 || id == 7 || id == 11 || id == 14 || id == 43 || id == 52) continue;
        if (x) states += ",";
        const auto a = std::to_string(x);
        const auto b = std::to_string(++x);
        const auto ring = "[[" + a + ",0],[" + b + ",0],[" + b + ",1],[" +
                          a + ",1],[" + a + ",0]]";
        states += R"({"type":"Feature","properties":{"GEOID":")";
        states += std::to_string(100 + id).substr(1);
        states += R"("},"geometry":{)";
        if (id == 26)
            states += R"("type":"MultiPolygon","coordinates":[[)" + ring + "]]}}";
        else
            states += R"("type":"Polygon","coordinates":[)" + ring + "]}}";
    }
    return {states + "]}",
        R"json({"type":"FeatureCollection","features":[
          {"type":"Feature","properties":{"FEATURECLA":"International boundary (verify)"},
           "geometry":{"type":"LineString","coordinates":[[-180,90,5],[180,-90]]}},
          {"type":"Feature","properties":{},
           "geometry":{"type":"MultiLineString","coordinates":[[[0,0],[1,1]],[[2,2],[3,3]]]}}
        ]})json",
        R"({"type":"FeatureCollection","features":[{"type":"Feature","properties":{},
           "geometry":{"type":"LineString","coordinates":[[-120,49],[-120,66]]}}]})",
        "Synthetic credit", StateEmphasis{"26", "Michigan"}};
}

bool rejected(BoundaryDocuments documents) {
    try {
        GeoJsonBoundaryProvider(std::move(documents)).load();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}
}

int main() {
    auto data = fixture();
    GeoJsonBoundaryProvider provider(data);
    BoundaryLayer layer;
    layer.replace(provider.load());
    const auto& groups = layer.snapshot().regions;
    if (groups.size() != 5 || layer.snapshot().attribution != data.attribution) return 1;
    constexpr double pi = std::numbers::pi;
    if (groups[0].kind != BoundaryKind::country ||
        groups[0].paths != std::vector<Polyline>{{{-pi,pi/2},{pi,-pi/2}}}) return 2;
    if (groups[1].kind != BoundaryKind::disputed || groups[1].paths.size() != 2) return 3;
    if (groups[2].kind != BoundaryKind::state || groups[2].paths.size() != 49) return 4;
    if (!groups[3].emphasized || groups[3].name != "Michigan" ||
        groups[3].paths.size() != 1 || groups[3].paths.front().size() != 5) return 5;
    if (groups[4].name != "Canadian province and territory boundaries" ||
        groups[4].paths.front().back().latitude_rad <= pi/3) return 6;
    data.emphasis.reset();
    if (GeoJsonBoundaryProvider(data).load().regions.size() != 4) return 7;
    data.emphasis = StateEmphasis{"99", "Unknown"};
    if (!rejected(data)) return 8;
    for (const auto* bad : {"91", "1e999", "true", "null", "NaN"}) {
        data = fixture();
        data.countries.replace(data.countries.find("90"), 2, bad);
        if (!rejected(data)) return 9;
    }
    data = fixture();
    data.states.replace(data.states.find("\"01\""), 4, "\"02\"");
    if (!rejected(data)) return 10;
    data = fixture();
    data.provinces = R"({"type":"FeatureCollection","features":[]})";
    if (!rejected(data)) return 11;
    data = fixture();
    data.attribution.clear();
    if (!rejected(data)) return 12;
    data = fixture();
    data.states.replace(data.states.find("Polygon"), 7, "Point");
    if (!rejected(data)) return 13;
    data = fixture();
    data.countries.insert(1, R"("crs":{"properties":{"name":"EPSG:3857"}},)");
    if (!rejected(data)) return 14;
    data = fixture();
    data.states.replace(data.states.find("[0,0]]"), 6, "[0,1]]");
    if (!rejected(data)) return 15;
    data = fixture();
    data.attribution.assign(241, 'X');
    if (!rejected(data)) return 16;
    data = fixture();
    const auto root = std::filesystem::path(EARTHFORGE_FIXTURE_DIR);
    std::filesystem::create_directories(root);
    std::ofstream(root/"states.json") << data.states;
    std::ofstream(root/"countries.json") << data.countries;
    std::ofstream(root/"provinces.json") << data.provinces;
    Catalog catalog(root, {{"us","Census",DatasetKind::boundaries,"states.json"},
        {"world","Natural Earth",DatasetKind::boundaries,"countries.json"},
        {"ca","Natural Earth",DatasetKind::boundaries,"provinces.json"},
        {"style","Example",DatasetKind::style,"states.json"}});
    GeoJsonBoundaryProvider local(read_boundary_documents(catalog, "us", "world", "ca", data.emphasis));
    const auto snapshot = local.load();
    if (snapshot.attribution != "Census · Natural Earth" || snapshot.regions.size() != 5) return 17;
    try { read_boundary_documents(catalog, "style", "world", "ca"); return 18; }
    catch (const std::invalid_argument&) {}
}
