#include "../../apps/earthforge-viewer/feature_stream.hpp"
#include "../fixtures/vector.hpp"
#include "earthforge/datasets/vector_pack.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <gtest/gtest.h>
#include <numbers>
#include <sqlite3.h>
#include <stdexcept>
#include <zlib.h>

using namespace earthforge;
using namespace earthforge::fixtures;
namespace {
#ifdef EARTHFORGE_GDAL_REFERENCE
bool parity(const FeatureTile& native, const FeatureTile& reference) {
    if (native.content.size() != reference.content.size())
        return false;
    for (std::size_t i = 0; i < native.content.size(); ++i) {
        const auto& a = native.content[i];
        const auto& b = reference.content[i];
        if (a.style() != b.style() || a.paths.size() != b.paths.size())
            return false;
        for (const auto& [key, text] : a.attributes)
            if (!b.attributes.contains(key) || b.attributes.at(key) != text)
                return false;
        for (std::size_t j = 0; j < a.paths.size(); ++j) {
            const auto& path = b.paths[j];
            if (a.paths[j].size() != path.size())
                return false;
            for (auto point : a.paths[j]) {
                if (!std::any_of(path.begin(), path.end(), [&](auto other) {
                        return std::abs(point.longitude_rad - other.longitude_rad) < 1e-10 &&
                               std::abs(point.latitude_rad - other.latitude_rad) < 1e-10;
                    }))
                    return false;
            }
        }
    }
    return true;
}
#endif
/** @brief Provide only zoom-four fragments for corridor fallback tests.
 */
struct Children final : VectorTileProviderIf {
    unsigned loads = 0; ///< Number of child tiles served.
    /** @brief Identify fixture contents.
     * @return Fixed cache version.
     */
    std::string revision() const override { return "fixture-v1"; }
    /** @brief Serve a synthetic freeway at zoom four.
     * @param key Requested address.
     * @return Child tile or no coverage.
     */
    std::optional<FeatureTile> load(TileKey key, std::stop_token) override {
        if (key.level != 4)
            return {};
        ++loads;
        GeographicFeature f;
        f.id = "road";
        f.data = RoadFeature{MapFeature::freeway, "R1", "", false, false, 0};
        f.paths = {{{0, 0}, {0.000001, 0}, {0.01, 0.01}}};
        return FeatureTile{"national", "Credit", tile_extent(key), {f}};
    }
};
} // namespace
TEST(VectorPack, ReadsAndValidatesTiles) {
    namespace fs = std::filesystem;
    const fs::path dir(EARTHFORGE_VECTOR_FIXTURE);
    fs::create_directories(dir);
    const auto path = dir / "synthetic.mbtiles";
    sqlite3* db = nullptr;
    ASSERT_FALSE((sqlite3_open(path.string().c_str(), &db) != SQLITE_OK)) << "case 1";
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> owner(db, sqlite3_close);
    ASSERT_FALSE(
        (sqlite3_exec(db,
                      "CREATE TABLE IF NOT EXISTS tiles(zoom_level,tile_column,tile_row,tile_data);"
                      "DELETE FROM tiles;",
                      nullptr, nullptr, nullptr) != SQLITE_OK))
        << "case 2";
    sqlite3_stmt* stmt = nullptr;
    ASSERT_FALSE((sqlite3_prepare_v2(db, "INSERT INTO tiles VALUES (2,1,3,?)", -1, &stmt,
                                     nullptr) != SQLITE_OK))
        << "case 3";
    const auto bytes = motorway();
    sqlite3_bind_blob(stmt, 1, bytes.data(), static_cast<int>(bytes.size()), SQLITE_TRANSIENT);
    const auto status = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    auto truncated = gzip(motorway());
    truncated.pop_back();
    const std::vector<std::string> samples{
        gzip(motorway()),
        gzip(""),
        std::string{26, 8, 1},
        truncated,
        gzip(std::string(16777217, 'a')),
        shapes(),
        std::string{26, 2, 120, 3},
        field(26, std::string{120, 2} + field(10, "building") +
                      field(18, std::string{24, 3} +
                                    field(34, std::string{9, 0, 0, 18, 0, 2, 2, 0, 15})))};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        ASSERT_FALSE((sqlite3_prepare_v2(db, "INSERT INTO tiles VALUES (4,?,15,?)", -1, &stmt,
                                         nullptr) != SQLITE_OK))
            << "case 8";
        sqlite3_bind_int(stmt, 1, static_cast<int>(i));
        sqlite3_bind_blob(stmt, 2, samples[i].data(), static_cast<int>(samples[i].size()),
                          SQLITE_TRANSIENT);
        const int inserted = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        ASSERT_FALSE((inserted != SQLITE_DONE)) << "case 9";
    }
    ASSERT_FALSE((sqlite3_exec(db,
                               "INSERT INTO tiles SELECT 4,15,15,tile_data FROM tiles "
                               "WHERE zoom_level=4 AND tile_column=5",
                               nullptr, nullptr, nullptr) != SQLITE_OK))
        << "case 19";
    owner.reset();
    ASSERT_FALSE((status != SQLITE_DONE)) << "case 4";
    const auto modified = fs::last_write_time(path);
    // Instantiate the viewer revision path with the platform's actual file clock.
    {
        MapPack pack;
        pack.regional = path;
        FeatureStream stream(pack);
    }
    auto timing = std::make_shared<VectorTiming>();
    auto source =
        open_vector_pack(path, "test", "1", "Credit", false, true, {timing, false, false});
    auto tile = source->load({2, 1, 0}, {});
    ASSERT_FALSE((!tile || tile->content.size() != 1 ||
                  tile->content[0].style() != MapFeature::freeway ||
                  !tile->extent.contains(tile->content[0].paths.front().front()) ||
                  source->load({2, 1, 3}, {}) || timing->last.status != VectorStatus::missing ||
                  fs::last_write_time(path) != modified))
        << "case 5";
    std::stop_source stop;
    stop.request_stop();
    ASSERT_FALSE((source->load({4, 0, 0}, stop.get_token()) ||
                  timing->last.status != VectorStatus::cancelled))
        << "case 10";
    for (unsigned x : {2U, 3U, 4U, 6U, 7U}) {
        try {
            source->load({4, x, 0}, {});
            FAIL() << "case 11";
        } catch (const std::runtime_error& error) {
            const auto expected = x == 6 ? VectorStatus::unsupported : VectorStatus::malformed;
            ASSERT_FALSE((!std::string_view(error.what()).starts_with("dataset=test/1/") ||
                          timing->last.status != expected || timing->last.reason.empty()))
                << "case 12";
        }
    }
    auto compressed = source->load({4, 0, 0}, {});
    auto empty = source->load({4, 1, 0}, {});
    ASSERT_FALSE((!compressed || compressed->content.size() != 1 ||
                  compressed->content.front().attributes.at("class") != "motorway" || !empty ||
                  !empty->content.empty() || timing->last.status != VectorStatus::empty ||
                  timing->last.compression != "gzip"))
        << "case 13";
    auto seam = source->load({4, 15, 0}, {});
    ASSERT_FALSE((!seam || seam->content.size() != 4 ||
                  seam->content[2].paths[0].back().longitude_rad != std::numbers::pi ||
                  timing->last.status != VectorStatus::decoded))
        << "case 18";
    auto points =
        open_vector_pack(path, "test", "1", "Credit", false, true, VectorOptions::for_queries());
    auto multi = points->load({4, 5, 0}, {});
    ASSERT_FALSE((!multi || multi->content.size() != 6)) << "case 14";
    const auto& rows = multi->content;
    const auto& building = std::get<BuildingFeature>(rows[0].data);
    ASSERT_FALSE((building.height_m != 20 || building.minimum_height_m != 3 ||
                  rows[0].paths.size() != 2 || rows[1].paths.size() != 1 ||
                  rows[0].paths[0].front() != rows[0].paths[0].back() ||
                  rows[2].paths[0].front().longitude_rad != multi->extent.southwest.longitude_rad ||
                  rows[2].paths[0].back().longitude_rad != multi->extent.northeast.longitude_rad ||
                  rows[4].paths[0].size() != 1 ||
                  std::abs(rows[5].paths[0].front().latitude_rad -
                           std::atan(std::sinh(std::numbers::pi * 0.9375))) > 1e-13))
        << "case 15";
    Geography scene({retain(*multi)});
    const auto pois = scene.nearby({rows[5].paths.front().front(), 2e7, 5, "cafe", "ONE"});
    ASSERT_FALSE((pois.size() != 1 || pois.front().distance_m != 0 ||
                  pois.front().feature().id != rows[5].id ||
                  pois.front().feature().attributes.at("mvt_id") != "42" ||
                  pois.front().tile->attribution != "Credit"))
        << "case 30";
    auto position = [](double x, double y) {
        return GeographicPoint{std::numbers::pi * (2 * (5 + x / 32) / 16 - 1),
                               std::atan(std::sinh(std::numbers::pi * (1 - 2 * y / 512)))};
    };
    ASSERT_FALSE((!scene.containing(position(6, 6), 15).empty() ||
                  scene.containing(position(12, 12), 15).size() != 1))
        << "case 16";
    ASSERT_FALSE((!scene.nearby({position(6, 6), 1, 2, "buildings"}).empty() ||
                  scene.nearby({position(12, 12), 0, 2, "buildings"}).size() != 1))
        << "case 31";
#ifdef EARTHFORGE_GDAL_REFERENCE
    auto oracle = open_vector_pack(path, "test", "1", "Credit", false, true, {{}, false, true});
    for (TileKey key : {TileKey{2, 1, 0}, TileKey{4, 0, 0}, TileKey{4, 5, 0}}) {
        auto native = source->load(key, {});
        auto reference = oracle->load(key, {});
        ASSERT_FALSE((!native || !reference || !parity(*native, *reference))) << "case 17";
    }
#endif
    auto child = std::make_unique<Children>();
    auto* count = child.get();
    const auto cache = dir / "derived";
    fs::remove(cache / "earthforge-corridor-3-2-1.json");
    auto corridors = generalized_corridors(std::move(child), cache);
    auto result = corridors->load({3, 2, 1}, {});
    ASSERT_FALSE((!result || result->content.size() != 4 ||
                  result->content.front().paths.front().size() != 2 || count->loads != 4))
        << "case 6";
    auto cached = corridors->load({3, 2, 1}, {});
    ASSERT_FALSE((!cached || cached->content.size() != 4 || count->loads != 4 ||
                  cached->content.front().paths != result->content.front().paths))
        << "case 7";
}
