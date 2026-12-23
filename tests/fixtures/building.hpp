#pragma once
#include <filesystem>
#include <fstream>

namespace earthforge::fixtures {
inline void write_building(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    fs::create_directories(root / "cell");
    std::ofstream(root / "manifest.json")
        << R"({"schema":3,"tiles":[{"id":"cell","bounds_deg":[0,0,1,1],"buildings_count":2}]})";
    std::ofstream(root / "cell/buildings.json") << R"({"attribution":"Fixture","buildings":[
 {"ring_rad":[[0,0],[0.01,0],[0,0.01],[0,0]],"height_source":"osm-height","height_m":12,"min_height_m":3,
 "holes_rad":[[[0.001,0.001],[0.002,0.001],[0.001,0.002],[0.001,0.001]]],"is_part":true},
 {"ring_rad":[[0,0],[0.01,0],[0,0.01],[0,0]],"height_source":"placeholder","height_m":6}]})";
}
} // namespace earthforge::fixtures
