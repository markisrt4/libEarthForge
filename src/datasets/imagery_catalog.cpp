#include "earthforge/datasets/imagery_catalog.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <utility>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace earthforge {
namespace fs = std::filesystem;
namespace {
using Json = nlohmann::json;
// Retain only renderer metadata; provenance remains in the original manifest.
Json read_metadata(const fs::path& path) {
    std::ifstream input(path);
    const auto filter = [](int depth, Json::parse_event_t event, Json& value) {
        if (depth == 1 && event == Json::parse_event_t::key) {
            const auto& key = value.get_ref<const std::string&>();
            return key == "schema" || key == "image" || key == "bounds_deg" ||
                   key == "width" || key == "height" || key == "attribution";
        }
        return true;
    };
    return Json::parse(input, filter);
}
bool inside(const fs::path& root, const fs::path& path) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}
void collect(const fs::path& root, const fs::path& directory, std::set<fs::path>& paths) {
    if (!fs::is_directory(directory) || !inside(root, fs::canonical(directory)))
        return;
    for (const auto& entry : fs::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if (name.starts_with(".") || name.ends_with(".download") ||
            name.ends_with(".artifacts") || !entry.is_directory())
            continue;
        if (!inside(root, fs::canonical(entry.path())))
            continue;
        const auto manifest = entry.path() / "manifest.json";
        if (fs::is_regular_file(manifest) && inside(root, fs::canonical(manifest)))
            paths.insert(manifest);
    }
}
} // namespace
Catalog discover_imagery(const fs::path& directory) {
    const auto root = fs::canonical(directory);
    std::set<fs::path> paths;
    if (fs::is_regular_file(root / "manifest.json"))
        paths.insert(root / "manifest.json");
    collect(root, root, paths);
    collect(root, root / "map-packs", paths);
    collect(root, root / "maps/3d/packs", paths);
    std::vector<Dataset> assets;
    for (const auto& path : paths) {
        if (!inside(root, fs::canonical(path)) || fs::file_size(path) > 32ULL * 1024 * 1024) {
            std::cerr << "EarthForge imagery discovery skipped manifest (path or size): "
                      << path.lexically_relative(root).generic_string() << '\n';
            continue;
        }
        const auto m = read_metadata(path);
        if (!m.contains("image"))
            continue;
        if (m.at("schema") != 1)
            throw std::invalid_argument("Unsupported imagery schema");
        const auto b = m.at("bounds_deg").get<std::vector<double>>();
        const auto width = m.at("width").get<double>();
        const auto height = m.at("height").get<double>();
        if (b.size() != 4 || !std::isfinite(width) || !std::isfinite(height) ||
            width < 1 || height < 1 || width > 65536 || height > 65536 ||
            std::floor(width) != width || std::floor(height) != height)
            throw std::invalid_argument("Invalid imagery dimensions");
        const fs::path image = m.at("image").get<std::string>();
        if (image.is_absolute())
            throw std::invalid_argument("Absolute imagery path");
        const auto source = fs::canonical(path.parent_path() / image);
        if (!inside(fs::canonical(path.parent_path()), source))
            throw std::invalid_argument("Imagery escapes pack");
        Dataset asset{path.lexically_relative(root).generic_string(),
                      m.at("attribution").get<std::string>(), DatasetKind::imagery,
                      source.lexically_relative(root)};
        asset.coverage = AssetCoverage{b[0], b[1], b[2], b[3]};
        asset.degrees_per_pixel = std::max((b[2] - b[0]) / width, (b[3] - b[1]) / height);
        asset.decoded_bytes = static_cast<std::uint64_t>(width) *
                              static_cast<std::uint64_t>(height) * 4;
        assets.push_back(std::move(asset));
    }
    return Catalog(root, std::move(assets));
}
} // namespace earthforge
