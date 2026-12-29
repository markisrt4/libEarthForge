#include "earthforge/datasets/vector_pack.hpp"
#include <cmath>
#include <mathforge/geodesy/mercator.hpp>
#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>
#include <random>
#include <stdexcept>

namespace earthforge {
namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;
// Thin in projected pixel space, keeping both ends of every clipped fragment.
/** @brief Reduce intermediate vertices while retaining endpoints.
 * @param path WGS84 line edited in place.
 * @param level Target zoom controlling angular spacing.
 */
void thin(Polyline& path, unsigned level) {
    if (path.size() < 3)
        return;
    const double step = std::numbers::pi / (512 * (1u << level));
    // Retain the legacy finite machine-pole ordinate for exact polar vertices.
    const auto ordinate = [](double latitude_rad) {
        return std::abs(latitude_rad) == std::numbers::pi / 2
                   ? std::asinh(std::tan(latitude_rad))
                   : mathforge::mercator_ordinate(latitude_rad);
    };
    std::size_t n = 1;
    for (std::size_t i = 1; i + 1 < path.size(); ++i) {
        auto a = path[n - 1], b = path[i];
        if (std::hypot(b.longitude_rad - a.longitude_rad,
                       ordinate(b.latitude_rad) - ordinate(a.latitude_rad)) >= step)
            path[n++] = b;
    }
    path[n++] = path.back();
    path.resize(n);
}
/** @brief Serialize derived road geometry.
 * @param tile Generalized fragments.
 * @param revision Versioned tile identity.
 * @return Cache record with provenance.
 */
Json encode(const FeatureTile& tile, const std::string& revision) {
    Json rows = Json::array();
    for (const auto& f : tile.content) {
        const auto& road = std::get<RoadFeature>(f.data);
        Json paths = Json::array();
        for (const auto& path : f.paths) {
            Json line = Json::array();
            for (auto [x, y] : path)
                line.push_back({x, y});
            paths.push_back(std::move(line));
        }
        rows.push_back(Json::array({f.id, f.name, f.attributes, road.reference, road.surface,
                                    road.bridge, road.tunnel, road.layer, paths}));
    }
    return Json::array({revision, tile.dataset_id, tile.attribution, rows});
}
/** @brief Read a compatible corridor record.
 * @param file Local cache path.
 * @param revision Expected version and address.
 * @param key Target XYZ address.
 * @return Restored tile or no value on a cache miss.
 */
std::optional<FeatureTile> read(const fs::path& file, const std::string& revision, TileKey key) {
    std::ifstream input(file);
    if (!input)
        return {};
    try {
        const auto doc = Json::parse(input);
        if (doc.at(0) != revision)
            return {};
        FeatureTile tile{
            doc.at(1).get<std::string>(), doc.at(2).get<std::string>(), tile_extent(key), {}};
        for (const auto& row : doc.at(3)) {
            GeographicFeature f;
            row.at(0).get_to(f.id);
            row.at(1).get_to(f.name);
            row.at(2).get_to(f.attributes);
            f.minimum_zoom = 2;
            f.data = RoadFeature{MapFeature::freeway,          row.at(3).get<std::string>(),
                                 row.at(4).get<std::string>(), row.at(5).get<bool>(),
                                 row.at(6).get<bool>(),        row.at(7).get<int>()};
            for (const auto& line : row.at(8)) {
                auto& path = f.paths.emplace_back();
                for (const auto& point : line)
                    path.push_back({point.at(0).get<double>(), point.at(1).get<double>()});
            }
            tile.content.push_back(std::move(f));
        }
        return tile;
    } catch (const Json::exception&) {
        return {};
    }
}
/** @brief Fill gaps at zooms two and three using zoom-four freeway fragments.
 */
class Corridors final : public VectorTileProviderIf {
    std::unique_ptr<VectorTileProviderIf> source_; ///< Exclusive upstream road provider.
    fs::path cache_; ///< Dedicated cache directory, empty for memory-only operation.
  public:
    /** @brief Wrap a national road source.
     * @param source Exclusive provider.
     * @param cache Optional persistence directory.
     */
    Corridors(std::unique_ptr<VectorTileProviderIf> source, fs::path cache)
        : source_(std::move(source)), cache_(std::move(cache)) {
        if (!source_)
            throw std::invalid_argument("Missing corridor provider");
        if (!cache_.empty())
            fs::create_directories(cache_);
    }
    /** @brief Version the generalization algorithm.
     * @return Algorithm and underlying dataset revision.
     */
    std::string revision() const override { return "corridor-v1/" + source_->revision(); }
    /** @brief Prefer native coverage before deriving missing corridors.
     * @param key Requested XYZ tile.
     * @param stop Cancellation token passed to child loads.
     * @return Source or generalized tile when available.
     */
    std::optional<FeatureTile> load(TileKey key, std::stop_token stop) override {
        auto tile = source_->load(key, stop);
        if (stop.stop_requested() || key.level < 2 || key.level >= 4 ||
            (tile && !tile->content.empty()))
            return tile;
        const auto prefix =
            std::to_string(key.level) + "-" + std::to_string(key.x) + "-" + std::to_string(key.y);
        const auto file = cache_ / ("earthforge-corridor-" + prefix + ".json");
        const auto version = revision() + "/" + prefix;
        if (!cache_.empty())
            if (auto cached = read(file, version, key))
                return cached;
        const unsigned factor = 1u << (4 - key.level);
        for (unsigned i = 0; i < factor; ++i)
            for (unsigned j = 0; j < factor; ++j) {
                if (stop.stop_requested())
                    return {};
                const TileKey child{4, key.x * factor + i, key.y * factor + j};
                auto part = source_->load(child, stop);
                if (!part)
                    continue;
                if (!tile)
                    tile = FeatureTile{part->dataset_id, part->attribution, tile_extent(key), {}};
                if (tile->dataset_id != part->dataset_id || tile->attribution != part->attribution)
                    throw std::runtime_error("Mixed corridor provenance");
                for (auto& f : part->content) {
                    if (!std::holds_alternative<RoadFeature>(f.data) ||
                        f.style() != MapFeature::freeway)
                        continue;
                    f.id =
                        "4/" + std::to_string(child.x) + "/" + std::to_string(child.y) + "/" + f.id;
                    f.minimum_zoom = 2;
                    f.maximum_zoom = 33;
                    for (auto& path : f.paths)
                        thin(path, key.level);
                    tile->content.push_back(std::move(f));
                }
            }
        if (stop.stop_requested())
            return {};
        if (tile && !cache_.empty() && version == revision() + "/" + prefix) {
            const auto content = encode(*tile, version).dump();
            const auto temporary =
                file.string() + "." + std::to_string(std::random_device{}()) + ".partial";
            std::unique_ptr<std::FILE, decltype(&std::fclose)> output(
                std::fopen(temporary.c_str(), "wbx"), std::fclose);
            if (!output)
                throw std::runtime_error("Cannot create corridor cache");
            const auto written = std::fwrite(content.data(), 1, content.size(), output.get());
            const auto closed = std::fclose(output.release());
            std::error_code error;
            if (written == content.size() && closed == 0) {
                fs::rename(temporary, file, error);
                if (!error)
                    return tile;
            }
            fs::remove(temporary, error);
            throw std::runtime_error("Cannot commit corridor cache");
        }
        return tile;
    }
};
} // namespace
std::unique_ptr<VectorTileProviderIf>
generalized_corridors(std::unique_ptr<VectorTileProviderIf> source, std::filesystem::path cache) {
    return std::make_unique<Corridors>(std::move(source), std::move(cache));
}
} // namespace earthforge
