#include "mvt.hpp"
#include <array>
#include <sstream>
#include <locale>
#include <numbers>
#include <chrono>
#include <sqlite3.h>
#include <stdexcept>
#include <zlib.h>

namespace earthforge {
namespace {
constexpr int limit = 16 * 1024 * 1024;

/** @brief Bind an already validated north-origin XYZ address to a TMS row.
 * @param db Borrowed immutable connection. @param key Address validated by tile_extent.
 * @return Statement retaining the blob through decoding.
 */
auto lookup(sqlite3* db, TileKey key) {
    sqlite3_stmt* stmt = nullptr;
    constexpr auto sql =
        "SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=?";
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        throw std::runtime_error("Invalid MBTiles schema");
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(stmt, sqlite3_finalize);
    const auto row = (1U << key.level) - 1 - key.y;
    if (sqlite3_bind_int64(stmt, 1, key.level) != SQLITE_OK ||
        sqlite3_bind_int64(stmt, 2, key.x) != SQLITE_OK ||
        sqlite3_bind_int64(stmt, 3, row) != SQLITE_OK)
        throw std::runtime_error("MBTiles address binding failed");
    return query;
}

/** @brief Expand a single gzip member with bounded scratch space.
 * @param input Compressed bytes. @param stop Cancellation between output blocks.
 * @return Plain payload. Throws on truncation, trailing data or overflow.
 */
std::string expand(std::string_view input, std::stop_token stop) {
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));
    stream.avail_in = static_cast<uInt>(input.size());
    if (inflateInit2(&stream, MAX_WBITS + 16) != Z_OK)
        throw std::runtime_error("gzip initialization");
    std::unique_ptr<z_stream, decltype(&inflateEnd)> cleanup(&stream, inflateEnd);
    std::array<char, 32768> block{};
    std::string output;
    while (!stop.stop_requested()) {
        stream.next_out = reinterpret_cast<Bytef*>(block.data());
        stream.avail_out = static_cast<uInt>(block.size());
        const int status = inflate(&stream, Z_NO_FLUSH);
        if (stream.total_out > limit)
            throw std::runtime_error("gzip expansion limit");
        output.append(block.data(), block.size() - stream.avail_out);
        if (status == Z_STREAM_END && stream.avail_in == 0)
            return output;
        if (status != Z_OK)
            throw std::runtime_error("invalid gzip stream");
    }
    return {};
}
/** @brief Decode immutable MBTiles rows into attributed geographic fragments.
 */
class VectorPack final : public VectorTileProviderIf {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db_{
        nullptr, sqlite3_close}; ///< Owned immutable SQLite connection.
    std::string id_;             ///< Dataset namespace.
    std::string revision_;       ///< Deployment checksum.
    std::string credit_;         ///< Display attribution.
    bool corridors_;             ///< Restrict decoding to major roads.
    VectorOptions options_;      ///< Diagnostic policy.
    bool political_;             ///< Include administrative boundaries.
  public:
    /** @brief Open a read-only SQLite archive.
     * @param path MBTiles file.
     * @param id Dataset namespace.
     * @param revision Deployment checksum.
     * @param credit Display attribution.
     * @param corridors Restrict decoding to major roads.
     * @param options Diagnostic policy.
     * @param political Include administrative boundaries.
     */
    VectorPack(const std::filesystem::path& path, std::string id, std::string revision,
               std::string credit, bool corridors, bool political, VectorOptions options)
        : id_(std::move(id)), revision_(std::move(revision)), credit_(std::move(credit)),
          corridors_(corridors), options_(std::move(options)), political_(political) {
#ifndef EARTHFORGE_GDAL_REFERENCE
        if (options_.reference)
            throw std::invalid_argument("GDAL reference disabled");
#endif
        if (id_.empty() || revision_.empty() || credit_.empty())
            throw std::invalid_argument("Missing vector provenance");
        std::string uri = "file:";
        for (char c : std::filesystem::canonical(path).string()) {
            if (c == '%')
                uri += "%25";
            else if (c == '?')
                uri += "%3F";
            else if (c == '#')
                uri += "%23";
            else
                uri += c;
        }
        uri += "?immutable=1";
        sqlite3* db = nullptr;
        const int status =
            sqlite3_open_v2(uri.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr);
        db_.reset(db);
        if (status != SQLITE_OK)
            throw std::runtime_error("Unable to open immutable vector archive");
        sqlite3_limit(db, SQLITE_LIMIT_LENGTH, limit + 1024);
    }
    /** @brief Identify this deployment.
     * @return Dataset namespace and checksum.
     */
    std::string revision() const override {
        return id_ + "/" + revision_ + (options_.reference ? "/ogr" : "/native1") +
               (corridors_ ? "/corridors" : "/all") + (political_ ? "/political" : "") +
               (options_.points ? "/points" : "");
    }
    /** @brief Translate XYZ to TMS and decode clipped MVT geometry.
     * @param key North-origin address.
     * @param stop Cancellation observed between features.
     * @return Decoded tile or no value for missing coverage or cancellation.
     * @throws std::runtime_error Archive or decoding failure.
     */
    std::optional<FeatureTile> load(TileKey key, std::stop_token stop) override {
        FeatureTile tile{id_, credit_, tile_extent(key), {}};
        VectorTiming scratch;
        auto& timing = options_.timing ? *options_.timing : scratch;
        auto& diagnostic = timing.last;
        diagnostic = {revision(), key, VectorStatus::archive, "unknown", {}};
        auto cancelled = [&] {
            diagnostic.status = VectorStatus::cancelled;
            return std::optional<FeatureTile>{};
        };
        if (stop.stop_requested())
            return cancelled();
        try {
            auto query = lookup(db_.get(), key);
            auto* stmt = query.get();
            const int status = sqlite3_step(stmt);
            if (status == SQLITE_DONE) {
                diagnostic.status = VectorStatus::missing;
                return {};
            }
            if (status != SQLITE_ROW)
                throw std::runtime_error("MBTiles read failed");
            diagnostic.status = VectorStatus::malformed;
            if (sqlite3_column_type(stmt, 0) != SQLITE_BLOB)
                throw std::runtime_error("non-blob tile");
            const int size = sqlite3_column_bytes(stmt, 0);
            diagnostic.compression = "plain";
            if (!size) {
                diagnostic.status = VectorStatus::empty;
                return tile;
            }
            const auto* data = static_cast<const char*>(sqlite3_column_blob(stmt, 0));
            if (!data || size > limit)
                throw std::runtime_error("payload limit");
            std::string_view bytes(data, static_cast<std::size_t>(size));
            std::string plain;
            if (bytes.starts_with("\x1f\x8b")) {
                diagnostic.compression = "gzip";
                if (size > limit / 2)
                    throw std::runtime_error("compressed limit");
                const auto start = std::chrono::steady_clock::now();
                plain = expand(bytes, stop);
                timing.inflate_s +=
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                bytes = plain;
            }
            if (!bytes.empty()) {
#ifdef EARTHFORGE_GDAL_REFERENCE
                if (options_.reference) {
                    mvt::reference(bytes, key, stop, corridors_, political_, tile);
                    diagnostic.status =
                        tile.content.empty() ? VectorStatus::empty : VectorStatus::decoded;
                } else
#endif
                    mvt::decode(bytes, key, stop, corridors_, political_, options_.points, tile,
                                timing);
            } else {
                diagnostic.status = VectorStatus::empty;
            }
            if (stop.stop_requested())
                return cancelled();
            return tile;
        } catch (const std::exception& error) {
            if (stop.stop_requested())
                return cancelled();
            if (dynamic_cast<const mvt::Unsupported*>(&error))
                diagnostic.status = VectorStatus::unsupported;
            diagnostic.reason = error.what();
            throw std::runtime_error(
                "dataset=" + diagnostic.dataset + " xyz=" + std::to_string(key.x) + "/" +
                std::to_string(key.y) + "/" + std::to_string(key.level) +
                " compression=" + diagnostic.compression + " reason=" + error.what());
        }
    }
};
} // namespace
std::optional<std::pair<GeographicPoint, GeographicPoint>>
vector_pack_bounds(const std::filesystem::path& archive) {
    sqlite3* raw = nullptr;
    const int status = sqlite3_open_v2(archive.string().c_str(), &raw,
                                       SQLITE_OPEN_READONLY, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (status != SQLITE_OK) return {};
    sqlite3_stmt* stmt = nullptr;
    const int prepared = sqlite3_prepare_v2(raw,
        "SELECT value FROM metadata WHERE name='bounds' LIMIT 2", -1, &stmt, nullptr);
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(stmt, sqlite3_finalize);
    if (prepared != SQLITE_OK || sqlite3_step(stmt) != SQLITE_ROW ||
        sqlite3_column_type(stmt, 0) != SQLITE_TEXT || sqlite3_column_bytes(stmt, 0) > 256)
        return {};
    const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    if (!value) return {};
    std::istringstream input(std::string(value, sqlite3_column_bytes(stmt, 0)));
    input.imbue(std::locale::classic());
    double west, south, east, north;
    char a, b, c;
    if (!(input >> west >> a >> south >> b >> east >> c >> north) ||
        a != ',' || b != ',' || c != ',' || !(input >> std::ws).eof() ||
        sqlite3_step(stmt) != SQLITE_DONE)
        return {};
    constexpr double radians = std::numbers::pi / 180;
    GeographicPoint sw{west * radians, south * radians}, ne{east * radians, north * radians};
    if (!valid_point(sw) || !valid_point(ne) || sw.latitude_rad > ne.latitude_rad)
        return {};
    return std::pair{sw, ne};
}
std::unique_ptr<VectorTileProviderIf> open_vector_pack(const std::filesystem::path& archive,
                                                       std::string dataset_id, std::string revision,
                                                       std::string attribution, bool corridors_only,
                                                       bool political, VectorOptions options) {
    return std::make_unique<VectorPack>(archive, std::move(dataset_id), std::move(revision),
                                        std::move(attribution), corridors_only, political,
                                        std::move(options));
}
} // namespace earthforge
