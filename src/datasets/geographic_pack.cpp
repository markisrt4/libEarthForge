#include "earthforge/datasets/building_pack.hpp"
#include "earthforge/datasets/terrain_pack.hpp"
#include "earthforge/geography/feature_model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <list>
#include <nlohmann/json.hpp>
#include <numbers>
#include <set>
#include <stdexcept>

namespace earthforge {
namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;
Json document(const fs::path& root, const fs::path& relative,
              std::uintmax_t limit = 2 * 1024 * 1024) {
    const auto path = fs::canonical(root / relative);
    const auto local = path.lexically_relative(root);
    if (local.empty() || *local.begin() == ".." || !fs::is_regular_file(path) ||
        fs::file_size(path) > limit)
        throw std::runtime_error("Invalid geographic pack path or size");
    return Json::parse(std::ifstream(path));
}
GeographicExtent extent(const Json& item) {
    const auto& b = item.at("bounds_deg");
    if (!b.is_array() || b.size() != 4)
        throw std::runtime_error("Invalid geographic bounds");
    constexpr auto rad = std::numbers::pi / 180;
    GeographicExtent result{{b[0].get<double>() * rad, b[1].get<double>() * rad},
                            {b[2].get<double>() * rad, b[3].get<double>() * rad}};
    if (!valid_point(result.southwest) || !valid_point(result.northeast) ||
        result.southwest.latitude_rad >= result.northeast.latitude_rad ||
        result.southwest.longitude_rad >= result.northeast.longitude_rad)
        throw std::runtime_error("Invalid geographic extent");
    return result;
}
struct Entry {
    fs::path path;
    GeographicExtent coverage;
    unsigned priority, minimum;
    std::string credit;
};
struct Grid {
    fs::path path;
    std::string datum;
    unsigned width, height;
    std::vector<double> samples;
    double sample(const GeographicExtent& bounds, GeographicPoint p) const {
        const auto [w, s] = bounds.southwest;
        const auto [e, n] = bounds.northeast;
        const double x = std::clamp((p.longitude_rad - w) / (e - w), 0., 1.) * (width - 1);
        const double y = std::clamp((n - p.latitude_rad) / (n - s), 0., 1.) * (height - 1);
        auto left = std::min(static_cast<unsigned>(x), width - 2);
        auto top = std::min(static_cast<unsigned>(y), height - 2);
        auto row = [&](unsigned j) {
            auto offset = j * width + left;
            return std::lerp(samples[offset], samples[offset + 1], x - left);
        };
        return std::lerp(row(top), row(top + 1), y - top);
    }
};
class TerrainPack final : public TerrainPackProviderIf {
    fs::path root_;
    std::string id_, credit_;
    HeightConversion convert_;
    std::vector<Entry> entries_;
    std::list<Grid> cache_;
    const Grid& grid(const Entry& entry) {
        auto found = std::find_if(cache_.begin(), cache_.end(),
                                  [&](const Grid& g) { return g.path == entry.path; });
        if (found != cache_.end()) {
            cache_.splice(cache_.begin(), cache_, found);
            return cache_.front();
        }
        const auto data = document(root_, entry.path / "terrain.json");
        Grid g{entry.path, data.at("vertical_datum").get<std::string>(),
               data.at("width").get<unsigned>(), data.at("height").get<unsigned>(),
               data.at("heights_m").get<std::vector<double>>()};
        if (g.datum.empty() || g.width < 2 || g.height < 2 || g.width > 129 || g.height > 129 ||
            g.samples.size() != g.width * g.height ||
            !std::all_of(g.samples.begin(), g.samples.end(),
                         [](double v) { return v >= -500 && v <= 9000; }))
            throw std::runtime_error("Invalid terrain grid");
        cache_.push_front(std::move(g));
        if (cache_.size() > 8)
            cache_.pop_back();
        return cache_.front();
    }

  public:
    TerrainPack(const fs::path& root, std::string id, HeightConversion convert)
        : root_(fs::canonical(root)), id_(std::move(id)), convert_(std::move(convert)) {
        const auto m = document(root_, "manifest.json");
        credit_ = m.at("attribution").get<std::string>();
        if (credit_.empty() || id_.empty())
            throw std::invalid_argument("Missing terrain provenance");
        if (m.at("schema") == 1) {
            entries_.push_back({{}, extent(m), 0, 0, credit_});
            return;
        }
        if ((m.at("schema") != 2 && m.at("schema") != 3) ||
            m.at("layers") != Json::array({"terrain"}) || !m.at("tiles").is_array() ||
            m.at("tiles").empty() || m.at("tiles").size() > 64)
            throw std::invalid_argument("Unsupported terrain mosaic");
        for (const auto& item : m.at("tiles")) {
            const fs::path path = item.at("path").get<std::string>();
            if (path.empty() || path.is_absolute() ||
                std::find(path.begin(), path.end(), "..") != path.end())
                throw std::invalid_argument("Unsafe terrain child");
            entries_.push_back({path, extent(item), item.value("detail_level", 0u),
                                item.value("minimum_zoom", 0u), credit_});
        }
        std::stable_sort(entries_.begin(), entries_.end(),
                         [](const Entry& a, const Entry& b) { return a.priority > b.priority; });
    }
    TerrainPack(const fs::path& root, HeightConversion convert)
        : root_(fs::canonical(root)), id_("regional-terrain"), convert_(std::move(convert)) {
        std::set<fs::path> packs;
        for (const auto& directory : {root_, root_ / "map-packs", root_ / "maps/3d/packs"}) {
            if (!fs::is_directory(directory))
                continue;
            const auto relative = fs::canonical(directory).lexically_relative(root_);
            if (relative.empty() || *relative.begin() == "..")
                continue;
            for (const auto& item : fs::directory_iterator(directory)) {
                const auto name = item.path().filename().string();
                if (name.starts_with(".") || !name.ends_with("-terrain-active") ||
                    !item.is_directory())
                    continue;
                const auto canonical = fs::canonical(item.path());
                const auto local = canonical.lexically_relative(root_);
                if (!local.empty() && *local.begin() != "..")
                    packs.insert(canonical);
            }
        }
        if (packs.size() > 128)
            throw std::runtime_error("Too many regional terrain packs");
        for (const auto& pack : packs) {
            TerrainPack regional(pack, pack.filename().string(), {});
            for (auto& entry : regional.entries_) {
                entry.path = pack.lexically_relative(root_) / entry.path;
                entries_.push_back(std::move(entry));
            }
        }
        std::stable_sort(entries_.begin(), entries_.end(),
                         [](const Entry& a, const Entry& b) { return a.priority > b.priority; });
    }

    std::optional<double> cached_height(GeographicPoint point, unsigned level) const override {
        for (const auto& entry : entries_) {
            if (entry.minimum > level || !entry.coverage.contains(point))
                continue;
            const auto found = std::find_if(cache_.begin(), cache_.end(),
                                            [&](const Grid& g) { return g.path == entry.path; });
            if (found == cache_.end())
                continue;
            const double value = found->sample(entry.coverage, point);
            const auto height =
                found->datum == "WGS84 ellipsoid"
                    ? std::optional<double>(value)
                    : (convert_ ? convert_(found->datum, point, value) : std::nullopt);
            if (height && std::isfinite(*height))
                return height;
        }
        return {};
    }
    std::vector<GeographicExtent> coverage() const {
        std::vector<GeographicExtent> result;
        result.reserve(entries_.size());
        for (const auto& entry : entries_)
            result.push_back(entry.coverage);
        return result;
    }
    std::string source_attribution() const override {
        std::set<std::string> credits;
        for (const auto& entry : entries_)
            credits.insert(entry.credit);
        std::string result;
        for (const auto& credit : credits) {
            if (!result.empty())
                result += " | ";
            result += credit;
        }
        return result;
    }
    std::optional<Tile<TerrainGrid>> load(TileKey key, std::stop_token stop) override {
        return load_extent(tile_extent(key), key.level, stop);
    }
    std::optional<Tile<TerrainGrid>> load_extent(GeographicExtent mesh, unsigned level,
                                                 std::stop_token stop) override {
        auto partial = load_partial_extent(mesh, level, stop);
        if (!partial || stop.stop_requested() ||
            !std::all_of(partial->content.valid.begin(), partial->content.valid.end(),
                         [](bool valid) { return valid; }))
            return {};
        return Tile<TerrainGrid>{std::move(partial->dataset_id), std::move(partial->attribution),
                                 mesh, std::move(partial->content.grid)};
    }
    std::optional<Tile<PartialTerrainGrid>> load_partial_extent(
        GeographicExtent mesh, unsigned level, std::stop_token stop) override {
        if (stop.stop_requested())
            return {};
        if (!valid_point(mesh.southwest) || !valid_point(mesh.northeast) ||
            mesh.southwest.longitude_rad >= mesh.northeast.longitude_rad ||
            mesh.southwest.latitude_rad >= mesh.northeast.latitude_rad)
            throw std::invalid_argument("Invalid terrain request extent");
        const auto [west, south] = mesh.southwest;
        const auto [east, north] = mesh.northeast;
        TerrainGrid result{33, 33, std::vector<double>(1089)};
        std::vector<bool> filled(1089, false);
        unsigned remaining = 1089;
        std::set<std::string> credits;
        for (const auto& entry : entries_) {
            if (stop.stop_requested())
                return {};
            if (entry.minimum > level || !entry.coverage.covers_terrain_sample(mesh))
                continue;
            const auto& source = grid(entry);
            for (unsigned row = 0; row < 33; ++row) {
                if (stop.stop_requested())
                    return {};
                for (unsigned col = 0; col < 33; ++col) {
                    const auto index = row * 33 + col;
                    GeographicPoint point{west + (east - west) * col / 32,
                                          north - (north - south) * row / 32};
                    if (filled[index] || !entry.coverage.contains(point))
                        continue;
                    if (std::abs(point.longitude_rad) == std::numbers::pi &&
                        (point.longitude_rad < entry.coverage.southwest.longitude_rad ||
                         point.longitude_rad > entry.coverage.northeast.longitude_rad))
                        point.longitude_rad = -point.longitude_rad;
                    const double value = source.sample(entry.coverage, point);
                    std::optional<double> height;
                    if (source.datum == "WGS84 ellipsoid")
                        height = value;
                    else if (convert_)
                        height = convert_(source.datum, point, value);
                    if (!height)
                        continue;
                    if (!std::isfinite(*height))
                        throw std::runtime_error("Non-finite ellipsoid height");
                    result.elevations_m[index] = *height;
                    filled[index] = true;
                    --remaining;
                    credits.insert(entry.credit);
                }
            }
            if (!remaining)
                break;
        }
        if (remaining == 1089 || stop.stop_requested())
            return {};
        std::string attribution;
        for (const auto& credit : credits) {
            if (!attribution.empty())
                attribution += " | ";
            attribution += credit;
        }
        return Tile<PartialTerrainGrid>{id_, std::move(attribution), mesh,
                                        {std::move(result), std::move(filled)}};
    }
};
} // namespace
std::vector<GeographicExtent> terrain_pack_coverage(const TerrainPackProviderIf& provider) {
    if (const auto* pack = dynamic_cast<const TerrainPack*>(&provider))
        return pack->coverage();
    return {};
}
std::unique_ptr<TerrainPackProviderIf> open_terrain_pack(const std::filesystem::path& root,
                                                         std::string id, HeightConversion convert) {
    return std::make_unique<TerrainPack>(root, std::move(id), std::move(convert));
}
std::unique_ptr<TerrainPackProviderIf> discover_terrain(const std::filesystem::path& root,
                                                        HeightConversion convert) {
    return std::make_unique<TerrainPack>(root, std::move(convert));
}
FeatureLease load_building_tile(const std::filesystem::path& directory, std::string id,
                                std::string_view tile_id, std::stop_token stop) {
    if (stop.stop_requested())
        return {};
    if (tile_id.empty() || tile_id.size() > 32 ||
        tile_id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") !=
            std::string_view::npos)
        throw std::invalid_argument("Invalid building cell identifier");
    const auto root = fs::canonical(directory);
    const auto manifest = document(root, "manifest.json");
    const auto& entries = manifest.at("tiles");
    const auto schema = manifest.at("schema").get<int>();
    if (schema < 1 || schema > 3 || !entries.is_array() || entries.size() > 1024)
        throw std::invalid_argument("Invalid building pack");
    for (const auto& entry : entries) {
        if (entry.at("id").get<std::string>() != tile_id)
            continue;
        if (stop.stop_requested())
            return {};
        const auto data = document(root, fs::path(tile_id) / "buildings.json", 10 * 1024 * 1024);
        const auto& buildings = data.at("buildings");
        if (!buildings.is_array() || buildings.size() > 10000 ||
            entry.at("buildings_count") != buildings.size())
            throw std::invalid_argument("Invalid building count");
        FeatureTile tile{
            std::move(id), data.at("attribution").get<std::string>(), extent(entry), {}};
        for (const auto& b : buildings) {
            if (stop.stop_requested())
                return {};
            GeographicFeature f;
            f.id = std::string(tile_id) + "/" + std::to_string(tile.content.size());
            auto ring = [&](const Json& points) {
                if (!points.is_array() || points.size() > 2000)
                    throw std::invalid_argument("Invalid building ring");
                auto& path = f.paths.emplace_back();
                for (const auto& point : points) {
                    if (!point.is_array() || point.size() != 2)
                        throw std::invalid_argument("Invalid footprint coordinate");
                    path.push_back({point[0].get<double>(), point[1].get<double>()});
                }
            };
            ring(b.at("ring_rad"));
            if (b.contains("holes_rad")) {
                const auto& holes = b.at("holes_rad");
                if (!holes.is_array() || holes.size() > 64)
                    throw std::invalid_argument("Invalid building courtyard count");
                for (const auto& hole : holes)
                    ring(hole);
            }
            const auto source = b.at("height_source").get<std::string>();
            if (source != "osm-height" && source != "levels-estimate" && source != "placeholder")
                throw std::invalid_argument("Invalid building height source");
            const bool outline = b.value("outline_only", false);
            BuildingFeature geometry;
            if (!outline && source != "placeholder") {
                geometry.height_m = b.at("height_m").get<double>();
                geometry.minimum_height_m = b.value("min_height_m", 0.);
                geometry.source =
                    source == "osm-height" ? HeightSource::reported : HeightSource::estimated;
            }
            f.data = geometry;
            f.attributes = {{"source_id", b.value("source_id", "")},
                            {"height_source", source},
                            {"is_part", b.value("is_part", false) ? "true" : "false"},
                            {"outline_only", outline ? "true" : "false"}};
            tile.content.push_back(std::move(f));
        }
        return retain(std::move(tile));
    }
    return {};
}
} // namespace earthforge
