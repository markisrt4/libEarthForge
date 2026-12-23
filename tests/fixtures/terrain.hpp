#pragma once
#include <filesystem>
#include <fstream>

namespace earthforge::fixtures {
inline void write_terrain(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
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
}
} // namespace earthforge::fixtures
