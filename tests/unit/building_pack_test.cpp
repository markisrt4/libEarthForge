#include "../failure.hpp"
#include "earthforge/datasets/building_pack.hpp"
#include <fstream>
int main() {
    namespace fs = std::filesystem;
    const fs::path root = "fixtures/buildings";
    fs::create_directories(root / "cell");
    std::ofstream(root / "manifest.json")
        << R"({"schema":3,"tiles":[{"id":"cell","bounds_deg":[0,0,1,1],"buildings_count":2}]})";
    std::ofstream(root / "cell/buildings.json") << R"({"attribution":"Fixture","buildings":[
 {"ring_rad":[[0,0],[0.01,0],[0,0.01],[0,0]],"height_source":"osm-height","height_m":12,"min_height_m":3,
 "holes_rad":[[[0.001,0.001],[0.002,0.001],[0.001,0.002],[0.001,0.001]]],"is_part":true},
 {"ring_rad":[[0,0],[0.01,0],[0,0.01],[0,0]],"height_source":"placeholder","height_m":6}]})";
    auto tile = earthforge::load_building_tile(root, "example", "cell");
    if (!tile || tile->content.size() != 2 || tile->content[0].paths.size() != 2)
        return earthforge::test_failure(1);
    const auto& part = std::get<earthforge::BuildingFeature>(tile->content[0].data);
    if (part.minimum_height_m != 3 || part.height_m != 12 || part.elevation_m ||
        std::get<earthforge::BuildingFeature>(tile->content[1].data).height_m)
        return earthforge::test_failure(2);
    if (earthforge::load_building_tile(root, "example", "missing"))
        return earthforge::test_failure(3);
}
