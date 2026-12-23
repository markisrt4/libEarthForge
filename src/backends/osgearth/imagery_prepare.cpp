#include "imagery_prepare.hpp"
#include <cstdlib>
#include <gdal.h>
#include <gdal_utils.h>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace earthforge::detail {
PreparedImagery::~PreparedImagery() {
    if (!directory.empty()) {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
}
PreparedResource prepare_imagery(const Dataset& asset, std::stop_token stop) {
    if (stop.stop_requested())
        return {};
    if (!asset.coverage)
        throw std::invalid_argument("Imagery coverage required");
    static std::once_flag registered;
    std::call_once(registered, [] {
        GDALAllRegister();
        // Process-wide GDAL block cache, separate from decoded raster residency.
        constexpr GIntBig limit = 64LL * 1024 * 1024;
        if (GDALGetCacheMax64() > limit)
            GDALSetCacheMax64(limit);
        std::cerr << "EarthForge GDAL block cache limit_bytes=" << GDALGetCacheMax64() << '\n';
    });
    auto result = std::make_shared<PreparedImagery>();
    auto pattern = (std::filesystem::temp_directory_path() / "earthforge-vrt-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const auto* directory = mkdtemp(buffer.data());
    if (!directory)
        throw std::runtime_error("Cannot create private imagery workspace");
    result->directory = directory;
    result->vrt = result->directory / "source.vrt";
    const auto& b = *asset.coverage;
    std::vector<std::string> args{"-of",
                                  "VRT",
                                  "-a_srs",
                                  "EPSG:4326",
                                  "-a_ullr",
                                  std::to_string(b.west),
                                  std::to_string(b.north),
                                  std::to_string(b.east),
                                  std::to_string(b.south)};
    if (asset.overview_pixels) {
        result->vrt = result->directory / "overview.tif";
        args[1] = "GTiff";
        const auto size = std::to_string(asset.overview_pixels);
        args.insert(args.end(), {"-outsize", size, size, "-r", "average", "-co", "TILED=YES", "-co",
                                 "COMPRESS=DEFLATE"});
    }
    std::vector<char*> argv;
    for (auto& arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    using DatasetHandle = std::unique_ptr<void, decltype(&GDALClose)>;
    DatasetHandle source(GDALOpen(asset.path.c_str(), GA_ReadOnly), GDALClose);
    if (!source)
        throw std::runtime_error("Cannot open imagery source");
    if (stop.stop_requested())
        return {};
    std::unique_ptr<GDALTranslateOptions, decltype(&GDALTranslateOptionsFree)> options(
        GDALTranslateOptionsNew(argv.data(), nullptr), GDALTranslateOptionsFree);
    if (!options)
        throw std::runtime_error("Cannot configure VRT");
    int error = 0;
    DatasetHandle output(GDALTranslate(result->vrt.c_str(), source.get(), options.get(), &error),
                         GDALClose);
    if (!output || error)
        throw std::runtime_error("Cannot prepare imagery VRT");
    output.reset();
    if (stop.stop_requested())
        return {};
    return result;
}
} // namespace earthforge::detail
