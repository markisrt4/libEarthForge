#include "earthforge/datasets/vector_pack.hpp"
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <gdal_priv.h>
#include <mutex>
#include <numbers>
#include <ogrsf_frmts.h>
#include <sqlite3.h>
#include <stdexcept>

namespace earthforge {
namespace {
/** @brief Original MVT fields indexed by source name.
 */
using Tags = std::map<std::string, std::string>;
/** @brief Look up a source field.
 * @param tags Original attributes.
 * @param key Field name.
 * @return Text or an empty string if absent.
 */
std::string tag(const Tags& tags, const char* key) {
    auto it = tags.find(key);
    return it == tags.end() ? std::string{} : it->second;
}
/** @brief Parse a numeric source field.
 * @tparam T Destination number type.
 * @param tags Source attributes.
 * @param key Field name.
 * @return Parsed value or no value on failure.
 */
template <class T> std::optional<T> number(const Tags& tags, const char* key) {
    const auto s = tag(tags, key);
    T value{};
    const auto result = std::from_chars(s.data(), s.data() + s.size(), value);
    if (result.ec != std::errc{} || result.ptr != s.data() + s.size() || !std::isfinite(value))
        return {};
    return value;
}
/** @brief Assign typed metadata and zoom limits from vector attributes.
 * @param f Feature to populate.
 * @param layer MVT layer name.
 * @param corridors Restrict transport to major corridors.
 * @return Whether to retain this feature.
 */
bool classify(GeographicFeature& f, std::string_view layer, bool corridors) {
    const auto& t = f.attributes;
    const auto kind = tag(t, "class");
    f.name = tag(t, "name");
    if (layer == "transportation") {
        RoadFeature r;
        if (kind == "motorway" || kind == "trunk") {
            r.classification = MapFeature::freeway;
            f.minimum_zoom = 2;
        } else if (corridors)
            return false;
        else if (kind == "primary") {
            r.classification = MapFeature::primary;
            f.minimum_zoom = 8;
        } else if (kind == "secondary" || kind == "tertiary") {
            r.classification = MapFeature::secondary;
            f.minimum_zoom = 10;
        } else if (kind == "minor" || kind == "residential" || kind == "unclassified" ||
                   kind == "living_street")
            f.minimum_zoom = 12.5;
        else if (kind == "service") {
            r.classification = MapFeature::service;
            f.minimum_zoom = 14;
        } else if (kind == "path" || kind == "track") {
            r.classification = MapFeature::paths;
            f.minimum_zoom = 14;
        } else
            return false;
        r.layer = number<int>(t, "layer").value_or(0);
        r.reference = tag(t, "ref");
        r.surface = tag(t, "surface");
        r.bridge = tag(t, "brunnel") == "bridge" || tag(t, "bridge") == "yes";
        r.tunnel = tag(t, "brunnel") == "tunnel" || tag(t, "tunnel") == "yes";
        f.data = std::move(r);
    } else if (corridors)
        return false;
    else if (layer == "building") {
        BuildingFeature b;
        b.height_m = number<double>(t, "height");
        if (b.height_m)
            b.source = HeightSource::reported;
        else {
            b.height_m = number<double>(t, "render_height");
            if (b.height_m)
                b.source = HeightSource::estimated;
        }
        b.minimum_height_m = number<double>(t, "min_height")
                                 .value_or(number<double>(t, "render_min_height").value_or(0));
        if (b.minimum_height_m < 0)
            b.minimum_height_m = 0;
        if (b.height_m && *b.height_m <= b.minimum_height_m) {
            b.height_m.reset();
            b.source = HeightSource::unknown;
        }
        b.levels = number<unsigned>(t, "building:levels");
        b.material = tag(t, "building:material");
        b.roof_shape = tag(t, "roof:shape");
        f.minimum_zoom = 12.5;
        f.data = std::move(b);
    } else if (layer == "boundary") {
        PoliticalFeature p;
        p.admin_level = number<unsigned>(t, "admin_level");
        p.kind = tag(t, "disputed") == "1"       ? BoundaryKind::disputed
                 : p.admin_level.value_or(2) > 2 ? BoundaryKind::state
                                                 : BoundaryKind::country;
        p.left = tag(t, "adm0_l");
        p.right = tag(t, "adm0_r");
        f.data = std::move(p);
    } else
        return false;
    return true;
}
/** @brief Invert Web Mercator coordinates.
 * @param line Projected line in metres.
 * @return Longitude and latitude in WGS84 radians.
 */
Polyline convert(const OGRLineString& line) {
    Polyline path;
    constexpr double radius_m = 6378137;
    for (int i = 0; i < line.getNumPoints(); ++i)
        path.push_back({std::clamp(line.getX(i) / radius_m, -std::numbers::pi, std::numbers::pi),
                        std::atan(std::sinh(line.getY(i) / radius_m))});
    return path;
}
/** @brief Decompose supported geometry into tile fragments.
 * @param geometry Borrowed OGR geometry.
 * @param source Metadata copied to each fragment.
 * @param tile Destination collection.
 */
void append(const OGRGeometry& geometry, const GeographicFeature& source, FeatureTile& tile) {
    if (geometry.IsEmpty())
        return;
    const auto type = wkbFlatten(geometry.getGeometryType());
    if (type == wkbMultiPolygon || type == wkbMultiLineString || type == wkbGeometryCollection) {
        const auto& parts = static_cast<const OGRGeometryCollection&>(geometry);
        for (int i = 0; i < parts.getNumGeometries(); ++i)
            append(*parts.getGeometryRef(i), source, tile);
        return;
    }
    auto f = source;
    f.id = source.id + "/" + std::to_string(tile.content.size());
    if (type == wkbPolygon && std::holds_alternative<BuildingFeature>(f.data)) {
        const auto& polygon = static_cast<const OGRPolygon&>(geometry);
        f.paths.push_back(convert(*polygon.getExteriorRing()));
        for (int i = 0; i < polygon.getNumInteriorRings(); ++i)
            f.paths.push_back(convert(*polygon.getInteriorRing(i)));
    } else if (type == wkbLineString && !std::holds_alternative<BuildingFeature>(f.data))
        f.paths.push_back(convert(static_cast<const OGRLineString&>(geometry)));
    else
        return;
    tile.content.push_back(std::move(f));
}
/** @brief Scope a GDAL virtual file to the lifetime of the borrowed SQLite blob.
 */
struct MemoryTile {
    std::string path; ///< Unique virtual filename under /vsimem/.
    /** @brief Unlink the staged file before finalizing its statement.
     */
    ~MemoryTile() { VSIUnlink(path.c_str()); }
};
/** @brief Decode immutable MBTiles rows into attributed geographic fragments.
 */
class VectorPack final : public VectorTileProviderIf {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db_{
        nullptr, sqlite3_close}; ///< Owned immutable SQLite connection.
    std::string id_;             ///< Dataset namespace.
    std::string revision_;       ///< Deployment checksum.
    std::string credit_;         ///< Display attribution.
    bool corridors_;             ///< Restrict decoding to major roads.
    bool political_;             ///< Include administrative boundaries.
  public:
    /** @brief Open a read-only SQLite archive.
     * @param path MBTiles file.
     * @param id Dataset namespace.
     * @param revision Deployment checksum.
     * @param credit Display attribution.
     * @param corridors Restrict decoding to major roads.
     * @param political Include administrative boundaries.
     */
    VectorPack(const std::filesystem::path& path, std::string id, std::string revision,
               std::string credit, bool corridors, bool political)
        : id_(std::move(id)), revision_(std::move(revision)), credit_(std::move(credit)),
          corridors_(corridors), political_(political) {
        static std::once_flag drivers;
        std::call_once(drivers, [] { GDALAllRegister(); });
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
    }
    /** @brief Identify this deployment.
     * @return Dataset namespace and checksum.
     */
    std::string revision() const override { return id_ + "/" + revision_; }
    /** @brief Translate XYZ to TMS and decode clipped MVT geometry.
     * @param key North-origin address.
     * @param stop Cancellation observed between features.
     * @return Decoded tile or no value for missing coverage or cancellation.
     * @throws std::runtime_error Archive or decoding failure.
     */
    std::optional<FeatureTile> load(TileKey key, std::stop_token stop) override {
        FeatureTile tile{id_, credit_, tile_extent(key), {}};
        if (stop.stop_requested())
            return {};
        sqlite3_stmt* stmt = nullptr;
        constexpr auto sql =
            "SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=?";
        if (sqlite3_prepare_v2(db_.get(), sql, -1, &stmt, nullptr) != SQLITE_OK)
            throw std::runtime_error("Invalid MBTiles schema");
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(stmt, sqlite3_finalize);
        sqlite3_bind_int(stmt, 1, key.level);
        sqlite3_bind_int(stmt, 2, key.x);
        sqlite3_bind_int(stmt, 3, (1u << key.level) - 1 - key.y);
        const int status = sqlite3_step(stmt);
        if (status == SQLITE_DONE)
            return {};
        if (status != SQLITE_ROW)
            throw std::runtime_error("MBTiles read failed");
        const auto* blob = static_cast<const GByte*>(sqlite3_column_blob(stmt, 0));
        const int size = sqlite3_column_bytes(stmt, 0);
        if (size == 0 && sqlite3_column_type(stmt, 0) == SQLITE_BLOB)
            return tile;
        if (!blob || size < 2 || size > 32 * 1024 * 1024)
            throw std::runtime_error("Invalid tile size");
        static std::atomic<unsigned long> serial{};
        MemoryTile file{"/vsimem/earthforge-" + std::to_string(++serial) + ".pbf"};
        auto* handle =
            VSIFileFromMemBuffer(file.path.c_str(), const_cast<GByte*>(blob), size, FALSE);
        if (!handle)
            throw std::runtime_error("Cannot stage vector tile");
        VSIFCloseL(handle);
        const auto name = blob[0] == 31 && blob[1] == 139 ? "/vsigzip/" + file.path : file.path;
        const std::string x = "X=" + std::to_string(key.x), y = "Y=" + std::to_string(key.y),
                          z = "Z=" + std::to_string(key.level);
        const char* options[] = {x.c_str(), y.c_str(), z.c_str(), "CLIP=YES", nullptr};
        const char* drivers[] = {"MVT", nullptr};
        std::unique_ptr<GDALDataset, decltype(&GDALClose)> dataset(
            static_cast<GDALDataset*>(GDALOpenEx(name.c_str(), GDAL_OF_VECTOR | GDAL_OF_READONLY,
                                                 drivers, options, nullptr)),
            GDALClose);
        if (!dataset)
            throw std::runtime_error("MVT decoding failed");
        for (int i = 0; i < dataset->GetLayerCount(); ++i) {
            auto* layer = dataset->GetLayer(i);
            const std::string group = layer->GetName();
            if (group != "transportation" && group != "boundary" && group != "building")
                continue;
            if (!political_ && group == "boundary")
                continue;
            if (corridors_ && group != "transportation")
                continue;
            if (!layer->GetSpatialRef() || !layer->GetSpatialRef()->IsProjected())
                throw std::runtime_error("Unreferenced MVT geometry");
            while (auto* raw = layer->GetNextFeature()) {
                std::unique_ptr<OGRFeature, decltype(&OGRFeature::DestroyFeature)> row(
                    raw, OGRFeature::DestroyFeature);
                if (stop.stop_requested())
                    return {};
                GeographicFeature f;
                f.id = std::to_string(key.level) + "/" + std::to_string(key.x) + "/" +
                       std::to_string(key.y) + "/" + group + "/" + std::to_string(row->GetFID());
                for (int j = 0; j < row->GetFieldCount(); ++j)
                    if (row->IsFieldSetAndNotNull(j))
                        f.attributes.emplace(row->GetFieldDefnRef(j)->GetNameRef(),
                                             row->GetFieldAsString(j));
                if (classify(f, group, corridors_) && row->GetGeometryRef())
                    append(*row->GetGeometryRef(), f, tile);
            }
        }
        return tile;
    }
};
} // namespace
std::unique_ptr<VectorTileProviderIf> open_vector_pack(const std::filesystem::path& archive,
                                                       std::string dataset_id, std::string revision,
                                                       std::string attribution, bool corridors_only,
                                                       bool political) {
    return std::make_unique<VectorPack>(archive, std::move(dataset_id), std::move(revision),
                                        std::move(attribution), corridors_only, political);
}
} // namespace earthforge
