#pragma once
#include "earthforge/datasets/map_pack.hpp"
#include "earthforge/datasets/vector_pack.hpp"
#include <cmath>
#include <locale>
#include <numbers>
#include <sstream>
#include <stdexcept>

namespace earthforge::detail {
// Resolve one explicitly trusted archive without scanning its directory or reading tile data.
inline MapPack road_archive(const std::filesystem::path& path, const std::string& dataset,
                            const std::string& revision, const std::string& attribution,
                            const std::string& bounds) {
    for (const auto* field : {&dataset, &revision, &attribution})
        if (field->find_first_not_of(" \t\r\n") == std::string::npos)
            throw std::invalid_argument("Road archive requires dataset, revision and credit");
    MapPack pack;
    pack.regional = std::filesystem::canonical(path);
    if (!std::filesystem::is_regular_file(pack.regional))
        throw std::invalid_argument("Expected a local road archive");
    pack.regional_credit = attribution;
    open_vector_pack(pack.regional, dataset, revision, attribution);
    Dataset asset{dataset, attribution, DatasetKind::vector, pack.regional};
    asset.format = "mvt-mbtiles";
    if (!bounds.empty()) {
        std::istringstream input(bounds);
        input.imbue(std::locale::classic());
        AssetCoverage c{};
        char a, b, d;
        if (!(input >> c.west >> a >> c.south >> b >> c.east >> d >> c.north) ||
            a != ',' || b != ',' || d != ',' || !(input >> std::ws).eof() ||
            !(c.west >= -180 && c.west < c.east && c.east <= 180 &&
              c.south >= -90 && c.south < c.north && c.north <= 90))
            throw std::invalid_argument("Expected road bounds west,south,east,north in degrees");
        asset.coverage = c;
    }
    pack.assets.push_back(std::move(asset));
    return pack;
}

inline auto road_bounds(const MapPack& pack) {
    auto bounds = vector_pack_bounds(pack.regional);
    constexpr double rad = std::numbers::pi / 180;
    for (const auto& asset : pack.assets) {
        if (asset.path != pack.regional || !asset.coverage)
            continue;
        const auto& c = *asset.coverage;
        GeographicPoint sw{c.west * rad, c.south * rad}, ne{c.east * rad, c.north * rad};
        if (bounds && (sw.longitude_rad < bounds->first.longitude_rad ||
                       sw.latitude_rad < bounds->first.latitude_rad ||
                       ne.longitude_rad > bounds->second.longitude_rad ||
                       ne.latitude_rad > bounds->second.latitude_rad))
            throw std::invalid_argument("Road bounds exceed declared archive coverage");
        bounds = std::pair{sw, ne};
    }
    return bounds;
}
} // namespace earthforge::detail
