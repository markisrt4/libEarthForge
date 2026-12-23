// ORC tools/map_builder schema and template, see docs/OpenRoadCode-LICENSE.
#include "earthforge/datasets/map_pack.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace earthforge {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;

struct AssetResolver {
    fs::path base;
    fs::path operator()(const fs::path& relative, bool directory = false) const {
        const auto path = fs::canonical(base / relative);
        const auto local = path.lexically_relative(base);
        if (local.empty() || *local.begin() == ".." ||
            (directory ? !fs::is_directory(path) : !fs::is_regular_file(path)))
            throw std::invalid_argument("Invalid map pack asset");
        return path;
    }
};

void check_header(const fs::path& file) {
        std::ifstream stream(file, std::ios::binary);
        char header[16]{};
        if (!stream.read(header, sizeof header) ||
            std::string_view(header, 16) != std::string_view("SQLite format 3\0", 16))
            throw std::invalid_argument("Invalid MBTiles database header");
}

// Resolve only explicitly inventoried local files, never a URL supplied by a style.
fs::path declared_asset(const AssetResolver& asset, const Json& artifacts,
                        const std::string& name) {
    const fs::path relative(name);
    if (relative.empty() || relative.is_absolute() || name.find(':') != std::string::npos)
        throw std::invalid_argument("Expected relative offline asset");
    for (const auto& part : relative)
        if (part == "..")
            throw std::invalid_argument("Invalid offline asset path");
    const auto& metadata = artifacts.at(name);
    const auto path = asset(relative);
    if (metadata.at("size") != fs::file_size(path))
        throw std::invalid_argument("Offline asset size mismatch");
    return path;
}

void resolve_standalone_style(const AssetResolver& asset, const Json& artifacts,
                              const Json& config, MapPack& result) {
    const auto path = declared_asset(asset, artifacts, config.at("style").get<std::string>());
    auto style = Json::parse(std::ifstream(path));
    if (style.at("version") != 8 || !style.at("sources").is_object() ||
        !style.at("layers").is_array() || style.contains("sprite") ||
        style.contains("imports") || style.contains("glyphs"))
        throw std::invalid_argument("Unsupported standalone offline style");
    Json sources = Json::object();
    for (const auto& [id, source] : style.at("sources").items()) {
        const auto type = source.at("type").get<std::string>();
        if (id.empty() || source.size() != 2 || (type != "vector" && type != "geojson"))
            throw std::invalid_argument("Unsupported standalone style source");
        const auto name = source.at(type == "vector" ? "url" : "data").get<std::string>();
        const auto file = declared_asset(asset, artifacts, name);
        if (type == "vector") {
            if (file != result.regional)
                throw std::invalid_argument("Unknown vector archive");
            sources[id] = {{"type", type}, {"url", "mbtiles://" + file.string()}};
        } else {
            if (file.extension() != ".geojson")
                throw std::invalid_argument("Expected GeoJSON source");
            sources[id] = {{"type", type}, {"data", "file://" + file.string()}};
            Dataset descriptor{id, result.regional_credit, DatasetKind::boundaries, file};
            descriptor.format = "geojson";
            descriptor.stored_bytes = fs::file_size(file);
            descriptor.sha256 = artifacts.at(name).value("sha256", "");
            result.assets.push_back(std::move(descriptor));
        }
    }
    for (const auto& layer : style.at("layers"))
        if (layer.value("type", "") != "background" &&
            !sources.contains(layer.value("source", "")))
            throw std::invalid_argument("Unknown standalone style layer source");
    result.style = Json{{"version", 8}, {"sources", sources},
                        {"layers", style.at("layers")}}.dump();
}

MapPack open_standalone_pack(const AssetResolver& asset) {
    const auto dataset = Json::parse(std::ifstream(asset("earthforge.json")));
    const auto& config = dataset.at("inputs").at("config");
    if (dataset.at("schema") != 1 || config.at("type") != "vector")
        throw std::invalid_argument("Invalid EarthForge vector dataset");
    const auto& artifacts = dataset.at("artifacts");
    if (!artifacts.is_object())
        throw std::invalid_argument("Invalid EarthForge artifact inventory");
    MapPack result;
    result.regional_credit = config.at("attribution").get<std::string>();
    if (result.regional_credit.find_first_not_of(" \t\r\n") == std::string::npos)
        throw std::invalid_argument("Missing vector attribution");
    for (const auto& [name, metadata] : artifacts.items()) {
        const fs::path relative(name);
        if (relative.extension() != ".mbtiles")
            continue;
        if (relative.is_absolute() || !result.regional.empty())
            throw std::invalid_argument("Expected one relative vector archive");
        for (const auto& part : relative)
            if (part == "..")
                throw std::invalid_argument("Invalid vector archive path");
        result.regional = asset(relative);
        const auto size = fs::file_size(result.regional);
        if (metadata.at("size") != size)
            throw std::invalid_argument("Vector archive size mismatch");
        Dataset descriptor{config.value("dataset", name), result.regional_credit,
                           DatasetKind::vector, result.regional};
        descriptor.format = "mvt-mbtiles";
        descriptor.license = config.value("license", "");
        descriptor.stored_bytes = size;
        descriptor.sha256 = metadata.value("sha256", "");
        result.assets.push_back(std::move(descriptor));
    }
    if (result.regional.empty())
        throw std::invalid_argument("Missing vector archive");
    check_header(result.regional);
    if (config.contains("style"))
        resolve_standalone_style(asset, artifacts, config, result);
    return result;
}

// Product-specific compatibility policy; not part of standalone discovery.
MapPack open_legacy_orc_pack(const AssetResolver& asset, bool shared) {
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
    fs::path regional, national;
    Json sources = Json::object();
    for (const auto* id : {"openroad", "national-freeways"}) {
        if (std::string_view(id) == "national-freeways" && !style.at("sources").contains(id))
            continue;
        const auto file = asset(std::string("maps/vector/") + (std::string_view(id) == "openroad"
                                                                   ? "openroadcode.mbtiles"
                                                                   : "us-freeways.mbtiles"));
        if (std::string_view(id) == "openroad")
            regional = file;
        else
            national = file;
        check_header(file);
        if (style.at("sources").at(id).at("type") != "vector")
            throw std::invalid_argument("Expected ORC vector source");
        sources[id] = {{"type", "vector"}, {"url", "mbtiles://" + file.string()}};
    }
    for (const auto& [id, name] :
         {std::pair{"reference-land", "world_land.geojson"},
          std::pair{"reference-lakes", "world_lakes.geojson"},
          std::pair{"subdivision-labels", "us_ca_subdivision_labels.geojson"}})
        sources[id] = {{"type", "geojson"},
                       {"data", "file://" + asset(boundaries / name).string()}};
    Json layers = Json::array();
    for (const auto& layer : style.at("layers"))
        if (layer.value("type", "") == "background" ||
            sources.contains(layer.value("source", ""))) {
            auto copy = layer;
            const std::string id = copy.value("id", "");
            if (shared &&
                (id.starts_with("buildings") || id.starts_with("motorways") ||
                 id.starts_with("national-motorways") || id.starts_with("primary-roads") ||
                 id.starts_with("secondary-roads") || id.starts_with("residential-roads") ||
                 id.starts_with("service-roads") || id == "paths"))
                continue;
            if (copy.value("type", "") == "line") {
                if (copy.value("source", "") == "national-freeways" &&
                    id.starts_with("national-motorways") && copy.value("minzoom", 0.0) > 2)
                    copy["minzoom"] = 2;
                const double factor = id.starts_with("primary-roads")                    ? 0.76
                                      : id.starts_with("secondary-roads")                ? 0.62
                                      : id.starts_with("residential-roads")              ? 0.48
                                      : id.starts_with("service-roads") || id == "paths" ? 0.36
                                                                                         : 1;
                if (factor < 1) {
                    auto& opacity = copy["paint"]["line-opacity"];
                    if (opacity.is_null())
                        opacity = factor;
                    else if (opacity.is_number())
                        opacity = opacity.get<double>() * factor;
                    else if (opacity.is_array() && opacity.size() >= 5 &&
                             opacity[0] == "interpolate" && opacity[2] == Json::array({"zoom"})) {
                        // Keep zoom at the expression root as required by the style spec.
                        for (std::size_t i = 4; i < opacity.size(); i += 2)
                            if (opacity[i].is_number())
                                opacity[i] = opacity[i].get<double>() * factor;
                    }
                }
            }
            layers.push_back(std::move(copy));
        }
    MapPack result{boundaries,
            Json{{"version", 8},
                 {"glyphs", style.at("glyphs")},
                 {"sources", sources},
                 {"layers", layers}}
                .dump(),
            regional, national};
    auto add_vector = [&](const char* id, const fs::path& path) {
        if (path.empty())
            return;
        Dataset descriptor{id, result.regional_credit, DatasetKind::vector, path};
        descriptor.format = "mvt-mbtiles";
        descriptor.stored_bytes = fs::file_size(path);
        result.assets.push_back(std::move(descriptor));
    };
    add_vector("openroad", regional);
    add_vector("national-freeways", national);
    if (!national.empty())
        result.assets.back().attribution.clear(); // Legacy manifest has no per-source credit.
    return result;
}
} // namespace

MapPack open_map_pack(const fs::path& root, bool shared) {
    const AssetResolver asset{fs::canonical(root)};
    if (shared && !fs::exists(asset.base / "build-manifest.json"))
        return open_standalone_pack(asset);
    return open_legacy_orc_pack(asset, shared);
}
} // namespace earthforge
