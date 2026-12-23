#include "../failure.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc == 2) {
        const auto pack = earthforge::open_map_pack(argv[1]);
        const auto style = nlohmann::json::parse(pack.style);
        if (pack.assets.size() != 2 || pack.regional_credit != "Test" ||
            pack.assets[1].attribution != pack.regional_credit || pack.assets[1].license != "CC0" ||
            pack.assets[0].sha256.size() != 64 || pack.assets[1].sha256.size() != 64 ||
            style.at("sources").at("base").at("url") != "mbtiles://" + pack.regional.string() ||
            style.at("sources").at("edge").at("data") != "file://" + pack.assets[1].path.string() ||
            style.at("layers") !=
                nlohmann::json::parse(
                    std::ifstream(std::filesystem::path(argv[1]) / "maps/styles/local.json"))
                    .at("layers"))
            return earthforge::test_failure(23);
        return 0;
    }
    namespace fs = std::filesystem;
    const fs::path root(EARTHFORGE_PACK_FIXTURE);
    const auto maps = root / "maps";
    for (const auto* directory :
         {"styles", "vector", "boundaries", "glyphs/KlokanTech Noto Sans CJK Regular"})
        fs::create_directories(maps / directory);
    std::ofstream(root / "build-manifest.json") << R"({"schema":2,"regions":[{}],"validation":{}})";
    std::ofstream(maps / "styles/openroadcode.json") << R"({
        "version":8,"sources":{"openroad":{"type":"vector"},"national-freeways":{"type":"vector"}},
        "layers":[{"id":"keep","source":"openroad"},{"id":"discard","source":"vehicle"},
            {"id":"national-motorways","source":"national-freeways","type":"line","minzoom":4,
             "paint":{"line-width":["interpolate",["linear"],["zoom"],4,1,8,3]}},
            {"id":"primary-roads","source":"openroad","type":"line"},
            {"id":"residential-roads","source":"openroad","type":"line",
             "paint":{"line-opacity":["interpolate",["linear"],["zoom"],12,0.5,18,1]}}]})";
    for (const auto* file :
         {"us_state_boundaries", "world_country_boundaries", "ca_province_territory_boundaries",
          "world_land", "world_lakes", "us_ca_subdivision_labels"})
        std::ofstream(maps / "boundaries" / (std::string(file) + ".geojson")) << "{}";
    std::ofstream(maps / "glyphs/KlokanTech Noto Sans CJK Regular/0-255.pbf") << "fixture";
    for (const auto* file : {"openroadcode.mbtiles", "us-freeways.mbtiles"})
        std::ofstream(maps / "vector" / file).write("SQLite format 3\0", 16);
    using Json = nlohmann::json;
    const auto original = Json::parse(std::ifstream(maps / "styles/openroadcode.json"));
    const auto pack = earthforge::open_map_pack(root);
    const auto shared = earthforge::open_map_pack(root, true);
    if (pack.assets.size() != 2 || pack.assets[0].path != pack.regional ||
        pack.assets[1].path != pack.national ||
        pack.assets[0].kind != earthforge::DatasetKind::vector ||
        pack.assets[0].stored_bytes != 16 || pack.assets[0].decoded_bytes != 0)
        return earthforge::test_failure(16);
    if (shared.regional.empty() || shared.national.empty() ||
        shared.style.find("primary-roads") != std::string::npos ||
        shared.style.find("national-motorways") != std::string::npos)
        return earthforge::test_failure(6);
    if (pack.boundaries != fs::canonical(maps / "boundaries") ||
        pack.style.find("mbtiles://") == std::string::npos ||
        pack.style.find("keep") == std::string::npos ||
        pack.style.find("discard") != std::string::npos)
        return earthforge::test_failure(1);
    const auto layers = Json::parse(pack.style).at("layers");
    if (layers.at(1).at("minzoom") != 2 ||
        layers.at(1).at("paint") != original.at("layers").at(2).at("paint") ||
        layers.at(2).at("paint").at("line-opacity") != 0.76 ||
        layers.at(3).at("paint").at("line-opacity").at(4) != 0.24 ||
        original != Json::parse(std::ifstream(maps / "styles/openroadcode.json")))
        return earthforge::test_failure(5);
    fs::remove(maps / "vector/us-freeways.mbtiles");
    try {
        earthforge::open_map_pack(root);
        return earthforge::test_failure(3);
    } catch (const fs::filesystem_error&) {
    }
    std::ofstream(maps / "styles/openroadcode.json") << R"({
        "version":8,"sources":{"openroad":{"type":"vector"}},
        "layers":[{"id":"keep","source":"openroad"}]})";
    const auto regional = earthforge::open_map_pack(root);
    if (regional.style.find("openroadcode.mbtiles") == std::string::npos ||
        regional.style.find("us-freeways.mbtiles") != std::string::npos)
        return earthforge::test_failure(4);
    std::ofstream(maps / "vector/openroadcode.mbtiles") << "truncated";
    try {
        earthforge::open_map_pack(root);
        return earthforge::test_failure(2);
    } catch (const std::invalid_argument&) {
    }
    fs::remove(root / "build-manifest.json");
    std::ofstream(maps / "vector/openroadcode.mbtiles").write("SQLite format 3\0", 16);
    std::ofstream(root / "earthforge.json") << R"({
        "schema":1,"inputs":{"config":{"type":"vector","attribution":"Fixture"}},
        "artifacts":{"maps/vector/openroadcode.mbtiles":{"size":16}}})";
    const auto standalone = earthforge::open_map_pack(root, true);
    if (standalone.regional != regional.regional || standalone.regional_credit != "Fixture" ||
        !standalone.boundaries.empty() || !standalone.style.empty())
        return earthforge::test_failure(7);
    std::ofstream(maps / "vector/openroadcode.mbtiles") << "truncated";
    try {
        earthforge::open_map_pack(root, true);
        return earthforge::test_failure(8);
    } catch (const std::invalid_argument&) {
    }
    const auto custom = root / "custom";
    fs::create_directories(custom);
    std::ofstream(custom / "region.mbtiles").write("SQLite format 3\0", 16);
    Json manifest = {{"schema", 1},
                     {"inputs", {{"config", {{"type", "vector"}, {"attribution", "Synthetic"}}}}},
                     {"artifacts", {{"custom/region.mbtiles", {{"size", 16}}}}}};
    manifest["inputs"]["config"]["dataset"] = "synthetic-vector";
    manifest["inputs"]["config"]["license"] = "Synthetic fixture license";
    manifest["artifacts"]["custom/region.mbtiles"]["sha256"] = std::string(64, 'a');
    auto write_manifest = [&] { std::ofstream(root / "earthforge.json") << manifest.dump(); };
    write_manifest();
    const auto generic = earthforge::open_map_pack(root, true);
    if (generic.regional != fs::canonical(custom / "region.mbtiles") ||
        generic.regional_credit != "Synthetic")
        return earthforge::test_failure(9);
    if (generic.assets.size() != 1 || generic.assets[0].id != "synthetic-vector" ||
        generic.assets[0].path != generic.regional ||
        generic.assets[0].attribution != "Synthetic" || generic.assets[0].format != "mvt-mbtiles" ||
        generic.assets[0].license != "Synthetic fixture license" ||
        generic.assets[0].stored_bytes != 16 || generic.assets[0].decoded_bytes != 0 ||
        generic.assets[0].sha256 != std::string(64, 'a'))
        return earthforge::test_failure(17);
    auto rejects = [&] {
        write_manifest();
        try {
            earthforge::open_map_pack(root, true);
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    manifest["artifacts"]["custom/region.mbtiles"]["size"] = 15;
    if (!rejects())
        return earthforge::test_failure(10);
    manifest["artifacts"]["custom/region.mbtiles"]["size"] = 16;
    std::ofstream(custom / "second.mbtiles").write("SQLite format 3\0", 16);
    manifest["artifacts"]["custom/second.mbtiles"] = {{"size", 16}};
    if (!rejects())
        return earthforge::test_failure(11);
    manifest["artifacts"] = {{"custom/../custom/region.mbtiles", {{"size", 16}}}};
    if (!rejects())
        return earthforge::test_failure(12);
    manifest["artifacts"] = {{(custom / "region.mbtiles").string(), {{"size", 16}}}};
    if (!rejects())
        return earthforge::test_failure(13);
    manifest["artifacts"] = Json::object();
    if (!rejects())
        return earthforge::test_failure(14);
    manifest["artifacts"] = {{"custom/region.mbtiles", {{"size", 16}}}};
    manifest["inputs"]["config"]["attribution"] = " ";
    if (!rejects())
        return earthforge::test_failure(15);

    manifest["inputs"]["config"]["attribution"] = "Synthetic";
    manifest["inputs"]["config"]["style"] = "custom/style.json";
    std::ofstream(custom / "reference.geojson") << "{}";
    manifest["artifacts"]["custom/reference.geojson"] = {{"size", 2}};
    Json style = {
        {"version", 8},
        {"sources",
         {{"arbitrary-base", {{"type", "vector"}, {"url", "custom/region.mbtiles"}}},
          {"reference", {{"type", "geojson"}, {"data", "custom/reference.geojson"}}}}},
        {"layers",
         Json::array({{{"id", "base"}, {"type", "line"}, {"source", "arbitrary-base"}},
                      {{"id", "reference"}, {"type", "fill"}, {"source", "reference"}}})}};
    auto write_style = [&] {
        const auto content = style.dump();
        std::ofstream(custom / "style.json") << content;
        manifest["artifacts"]["custom/style.json"] = {{"size", content.size()}};
        write_manifest();
    };
    write_style();
    const auto styled = earthforge::open_map_pack(root, true);
    const auto resolved = Json::parse(styled.style);
    if (styled.assets.size() != 2 || styled.assets[1].license != generic.assets[0].license ||
        resolved.at("sources").at("arbitrary-base").at("url") !=
            "mbtiles://" + generic.regional.string() ||
        resolved.at("sources").at("reference").at("data") !=
            "file://" + fs::canonical(custom / "reference.geojson").string())
        return earthforge::test_failure(18);
    style["layers"][0]["source"] = "unknown";
    write_style();
    if (!rejects())
        return earthforge::test_failure(19);
    style["layers"][0]["source"] = "arbitrary-base";
    style["sources"]["arbitrary-base"]["url"] = "https://example.org/tiles";
    write_style();
    if (!rejects())
        return earthforge::test_failure(20);
    style["sources"]["arbitrary-base"]["url"] = "custom/region.mbtiles";
    style["sprite"] = "https://example.org/sprite";
    write_style();
    if (!rejects())
        return earthforge::test_failure(21);
    style.erase("sprite");
    style["sources"]["reference"]["data"] = "custom/../custom/reference.geojson";
    write_style();
    if (!rejects())
        return earthforge::test_failure(22);
}
