#include "earthforge/datasets/terrain_pack.hpp"
#include "earthforge/geography/feature_model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <list>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace earthforge {
namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;
Json document(const fs::path& root, const fs::path& relative) {
    const auto path = fs::canonical(root / relative);
    const auto local = path.lexically_relative(root);
    if (local.empty() || *local.begin() == ".." || !fs::is_regular_file(path) ||
        fs::file_size(path) > 2 * 1024 * 1024)
        throw std::runtime_error("Invalid terrain pack path or size");
    return Json::parse(std::ifstream(path));
}
GeographicExtent extent(const Json& item) {
    const auto& b = item.at("bounds_deg");
    if (!b.is_array() || b.size() != 4)
        throw std::runtime_error("Invalid terrain bounds");
    constexpr auto rad = std::numbers::pi / 180;
    GeographicExtent result{{b[0].get<double>() * rad, b[1].get<double>() * rad},
                            {b[2].get<double>() * rad, b[3].get<double>() * rad}};
    if (!valid_point(result.southwest) || !valid_point(result.northeast) ||
        result.southwest.latitude_rad >= result.northeast.latitude_rad ||
        result.southwest.longitude_rad >= result.northeast.longitude_rad)
        throw std::runtime_error("Invalid terrain extent");
    return result;
}
struct Entry {
    fs::path path;
    GeographicExtent coverage;
    unsigned priority, minimum;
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
class TerrainPack final : public TerrainProviderIf {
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
            entries_.push_back({{}, extent(m), 0, 0});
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
                                item.value("minimum_zoom", 0u)});
        }
        std::stable_sort(entries_.begin(), entries_.end(),
                         [](const Entry& a, const Entry& b) { return a.priority > b.priority; });
    }
    std::optional<Tile<TerrainGrid>> load(TileKey key, std::stop_token stop) override {
        if (stop.stop_requested())
            return {};
        const auto mesh = tile_extent(key);
        const auto [west, south] = mesh.southwest;
        const auto [east, north] = mesh.northeast;
        TerrainGrid result{33, 33, std::vector<double>(1089)};
        std::array<bool, 1089> filled{};
        unsigned remaining = 1089;
        for (const auto& entry : entries_) {
            if (stop.stop_requested())
                return {};
            if (entry.minimum > key.level || !entry.coverage.covers_terrain_sample(mesh))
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
                }
            }
            if (!remaining && !stop.stop_requested())
                return Tile<TerrainGrid>{id_, credit_, mesh, std::move(result)};
        }
        return {};
    }
};
} // namespace
std::unique_ptr<TerrainProviderIf> open_terrain_pack(const std::filesystem::path& root,
                                                     std::string id, HeightConversion convert) {
    return std::make_unique<TerrainPack>(root, std::move(id), std::move(convert));
}
} // namespace earthforge
