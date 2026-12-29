#include "mvt.hpp"
#include <algorithm>
#include <atomic>
#include <mathforge/geodesy/mercator.hpp>
#include <gdal_priv.h>
#include <mutex>
#include <numbers>
#include <ogrsf_frmts.h>

namespace earthforge::mvt {
namespace {
/** @brief Invert Web Mercator coordinates.
 * @param line Projected line in metres.
 * @return Longitude and latitude in WGS84 radians.
 */
Polyline convert(const OGRLineString& line) {
    Polyline path;
    for (int i = 0; i < line.getNumPoints(); ++i) {
        const auto point = mathforge::inverse_mercator(
            {line.getX(i), line.getY(i)}, mathforge::equatorial_earth);
        path.push_back({std::clamp(point.longitude_rad, -std::numbers::pi, std::numbers::pi),
                        point.latitude_rad});
    }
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
} // namespace
void reference(std::string_view bytes, TileKey key, std::stop_token stop, bool corridors_,
               bool political_, FeatureTile& tile) {
    static std::once_flag registered;
    std::call_once(registered, [] { GDALAllRegister(); });
    const auto* blob = reinterpret_cast<const GByte*>(bytes.data());
    const auto size = bytes.size();
    static std::atomic<unsigned long> serial{};
    MemoryTile file{"/vsimem/earthforge-" + std::to_string(++serial) + ".pbf"};
    auto* handle = VSIFileFromMemBuffer(file.path.c_str(), const_cast<GByte*>(blob), size, FALSE);
    if (!handle)
        throw std::runtime_error("Cannot stage vector tile");
    VSIFCloseL(handle);
    const auto name = file.path;
    const std::string x = "X=" + std::to_string(key.x), y = "Y=" + std::to_string(key.y),
                      z = "Z=" + std::to_string(key.level);
    const char* options[] = {x.c_str(), y.c_str(), z.c_str(), "CLIP=YES", nullptr};
    const char* drivers[] = {"MVT", nullptr};
    std::unique_ptr<GDALDataset, decltype(&GDALClose)> dataset(
        static_cast<GDALDataset*>(
            GDALOpenEx(name.c_str(), GDAL_OF_VECTOR | GDAL_OF_READONLY, drivers, options, nullptr)),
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
                return;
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
}
} // namespace earthforge::mvt
