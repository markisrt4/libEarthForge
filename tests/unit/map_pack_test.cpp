#include "../failure.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include <fstream>
#include <stdexcept>

int main() {
    namespace fs = std::filesystem;
    const fs::path root(EARTHFORGE_PACK_FIXTURE);
    const auto maps = root / "maps";
    for (const auto* directory : {"styles", "vector", "boundaries", "glyphs/KlokanTech Noto Sans CJK Regular"})
        fs::create_directories(maps / directory);
    std::ofstream(root / "build-manifest.json") << R"({"schema":2,"regions":[{}],"validation":{}})";
    std::ofstream(maps / "styles/openroadcode.json") << R"({
        "version":8,"sources":{"openroad":{"type":"vector"},"national-freeways":{"type":"vector"}},
        "layers":[{"id":"keep","source":"openroad"},{"id":"discard","source":"vehicle"}]})";
    for (const auto* file : {"us_state_boundaries", "world_country_boundaries",
                             "ca_province_territory_boundaries", "world_land", "world_lakes",
                             "us_ca_subdivision_labels"})
        std::ofstream(maps / "boundaries" / (std::string(file) + ".geojson")) << "{}";
    std::ofstream(maps / "glyphs/KlokanTech Noto Sans CJK Regular/0-255.pbf") << "fixture";
    for (const auto* file : {"openroadcode.mbtiles", "us-freeways.mbtiles"})
        std::ofstream(maps / "vector" / file).write("SQLite format 3\0", 16);
    const auto pack = earthforge::open_map_pack(root);
    if (pack.boundaries != fs::canonical(maps / "boundaries") ||
        pack.style.find("mbtiles://") == std::string::npos ||
        pack.style.find("keep") == std::string::npos ||
        pack.style.find("discard") != std::string::npos) return earthforge::test_failure(1);
    std::ofstream(maps / "vector/openroadcode.mbtiles") << "truncated";
    try {
        earthforge::open_map_pack(root);
        return earthforge::test_failure(2);
    } catch (const std::invalid_argument&) {}
}
