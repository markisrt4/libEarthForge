#include "../failure.hpp"
#include "earthforge/datasets/vector_pack.hpp"
#include <atomic>
#include <sqlite3.h>
#include <stdexcept>

using namespace earthforge;
namespace {
// Synthetic single-layer MVT. All encoded lengths and command integers fit one byte.
std::string field(unsigned key, const std::string& payload) {
    return std::string{char(key), char(payload.size())} + payload;
}
std::string fixture() {
    const auto geometry = std::string{9, 20, 20, 10, 40, 40};
    const auto feature = field(18, std::string{0, 0}) + std::string{24, 2} + field(34, geometry);
    return field(26, std::string{120, 2} + field(10, "transportation") + field(18, feature) +
                         field(26, "class") + field(34, field(10, "motorway")));
}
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
int main() {
    namespace fs = std::filesystem;
    const fs::path dir(EARTHFORGE_VECTOR_FIXTURE);
    fs::create_directories(dir);
    const auto path = dir / "synthetic.mbtiles";
    sqlite3* db = nullptr;
    if (sqlite3_open(path.string().c_str(), &db) != SQLITE_OK)
        return test_failure(1);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> owner(db, sqlite3_close);
    if (sqlite3_exec(db,
                     "CREATE TABLE IF NOT EXISTS tiles(zoom_level,tile_column,tile_row,tile_data);"
                     "DELETE FROM tiles;",
                     nullptr, nullptr, nullptr) != SQLITE_OK)
        return test_failure(2);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "INSERT INTO tiles VALUES (2,1,3,?)", -1, &stmt, nullptr) !=
        SQLITE_OK)
        return test_failure(3);
    const auto bytes = fixture();
    sqlite3_bind_blob(stmt, 1, bytes.data(), static_cast<int>(bytes.size()), SQLITE_TRANSIENT);
    const auto status = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    owner.reset();
    if (status != SQLITE_DONE)
        return test_failure(4);
    const auto modified = fs::last_write_time(path);
    auto source = open_vector_pack(path, "test", "1", "Credit");
    auto tile = source->load({2, 1, 0}, {});
    if (!tile || tile->content.size() != 1 || tile->content[0].style() != MapFeature::freeway ||
        !tile->extent.contains(tile->content[0].paths.front().front()) ||
        source->load({2, 1, 3}, {}) || fs::last_write_time(path) != modified)
        return test_failure(5);
    auto child = std::make_unique<Children>();
    auto* count = child.get();
    const auto cache = dir / "derived";
    fs::remove(cache / "earthforge-corridor-3-2-1.json");
    auto corridors = generalized_corridors(std::move(child), cache);
    auto result = corridors->load({3, 2, 1}, {});
    if (!result || result->content.size() != 4 ||
        result->content.front().paths.front().size() != 2 || count->loads != 4)
        return test_failure(6);
    auto cached = corridors->load({3, 2, 1}, {});
    if (!cached || cached->content.size() != 4 || count->loads != 4 ||
        cached->content.front().paths != result->content.front().paths)
        return test_failure(7);
}
