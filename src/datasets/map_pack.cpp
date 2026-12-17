// ORC tools/map_builder schema and template, see docs/OpenRoadCode-LICENSE.
#include "earthforge/datasets/map_pack.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <string_view>
#include <utility>
#include <stdexcept>

namespace earthforge {
MapPack open_map_pack(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto base = fs::canonical(root);
    auto asset = [&](const fs::path& relative, bool directory = false) {
        const auto path = fs::canonical(base / relative);
        const auto local = path.lexically_relative(base);
        if (local.empty() || *local.begin() == ".." ||
            (directory ? !fs::is_directory(path) : !fs::is_regular_file(path)))
            throw std::invalid_argument("Invalid map pack asset");
        return path;
    };
    const auto manifest = Json::parse(std::ifstream(asset("build-manifest.json")));
    if (manifest.at("schema") != 2 || !manifest.at("regions").is_array() ||
        manifest.at("regions").empty() || !manifest.at("validation").is_object())
        throw std::invalid_argument("Expected validated ORC schema-2 map pack");
    auto style = Json::parse(std::ifstream(asset("maps/styles/openroadcode.json")));
    if (style.at("version") != 8 || !style.at("layers").is_array() ||
        !style.at("sources").is_object() || style.contains("sprite") || style.contains("imports"))
        throw std::invalid_argument("Unsupported offline map style");
    const auto boundaries = asset("maps/boundaries", true);
    for (const auto* file : {"us_state_boundaries.geojson", "world_country_boundaries.geojson",
                             "ca_province_territory_boundaries.geojson"})
        asset(boundaries / file);
    const auto glyphs = asset("maps/glyphs", true);
    asset(glyphs / "KlokanTech Noto Sans CJK Regular/0-255.pbf");
    style["glyphs"] = "file://" + glyphs.string() + "/{fontstack}/{range}.pbf";
    // Only known offline sources enter the renderer. EarthForge owns dynamic overlays.
    Json sources = Json::object();
    for (const auto* id : {"openroad", "national-freeways"}) {
        if (std::string_view(id) == "national-freeways" && !style.at("sources").contains(id))
            continue;
        const auto file = asset(std::string("maps/vector/") +
            (std::string_view(id) == "openroad" ? "openroadcode.mbtiles" : "us-freeways.mbtiles"));
        std::ifstream stream(file, std::ios::binary);
        char header[16]{};
        if (!stream.read(header, sizeof header) ||
            std::string_view(header, 16) != std::string_view("SQLite format 3\0", 16))
            throw std::invalid_argument("Invalid MBTiles database header");
        if (style.at("sources").at(id).at("type") != "vector")
            throw std::invalid_argument("Expected ORC vector source");
        sources[id] = {{"type", "vector"}, {"url", "mbtiles://" + file.string()}};
    }
    for (const auto& [id, name] : {std::pair{"reference-land", "world_land.geojson"},
                                   std::pair{"reference-lakes", "world_lakes.geojson"},
                                   std::pair{"subdivision-labels", "us_ca_subdivision_labels.geojson"}})
        sources[id] = {{"type","geojson"}, {"data","file://" + asset(boundaries / name).string()}};
    Json layers = Json::array();
    for (const auto& layer : style.at("layers"))
        if (layer.value("type", "") == "background" || sources.contains(layer.value("source", "")))
            layers.push_back(layer);
    return {boundaries, Json{{"version",8}, {"glyphs",style.at("glyphs")},
                             {"sources",sources}, {"layers",layers}}.dump()};
}
}
