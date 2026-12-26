#include "../../src/backends/osgearth/imagery_prepare.hpp"
#include <cstdlib>
#include <gdal.h>
#include <gtest/gtest.h>
#include <stdexcept>
#include <vector>

namespace {
using namespace earthforge;
using namespace earthforge::detail;
using DatasetHandle = std::unique_ptr<void, decltype(&GDALClose)>;

/// Private source fixture; prepared outputs own their own independent workspaces.
struct SourceFixture {
    std::filesystem::path directory;
    SourceFixture() {
        auto pattern =
            (std::filesystem::temp_directory_path() / "earthforge-imagery-test-XXXXXX").string();
        std::vector<char> buffer(pattern.begin(), pattern.end());
        buffer.push_back('\0');
        const auto* path = mkdtemp(buffer.data());
        if (!path)
            throw std::runtime_error("Cannot create imagery fixture");
        directory = path;
    }
    ~SourceFixture() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
};

TEST(NativeImagery, PreservesSourceAndMaterializesOverview) {
    SourceFixture fixture;
    const auto source_path = fixture.directory / "source.tif";
    GDALAllRegister();
    const auto driver = GDALGetDriverByName("GTiff");
    ASSERT_TRUE(driver);
    DatasetHandle source(GDALCreate(driver, source_path.c_str(), 8, 4, 1, GDT_Byte, nullptr),
                         GDALClose);
    ASSERT_TRUE(source);
    ASSERT_EQ(GDALFillRaster(GDALGetRasterBand(source.get(), 1), 42, 0), CE_None);
    source.reset();

    Dataset asset{"fixture", "credit", DatasetKind::imagery, source_path};
    asset.coverage = AssetCoverage{-90, 45, -88, 46};
    asset.degrees_per_pixel = 0.25;
    asset.decoded_bytes = 128;

    for (unsigned overview : {0u, 2u}) {
        asset.overview_pixels = overview;
        auto prepared = std::static_pointer_cast<PreparedImagery>(prepare_imagery(asset, {}));
        ASSERT_TRUE(prepared);
        const auto output_directory = prepared->directory;
        DatasetHandle output(GDALOpen(prepared->vrt.c_str(), GA_ReadOnly), GDALClose);
        ASSERT_TRUE(output);
        const int width = overview ? 2 : 8;
        const int height = overview ? 2 : 4;
        EXPECT_EQ(GDALGetRasterXSize(output.get()), width);
        EXPECT_EQ(GDALGetRasterYSize(output.get()), height);
        double transform[6]{};
        ASSERT_EQ(GDALGetGeoTransform(output.get(), transform), CE_None);
        EXPECT_DOUBLE_EQ(transform[0], -90);
        EXPECT_DOUBLE_EQ(transform[1], 2.0 / width);
        EXPECT_DOUBLE_EQ(transform[3], 46);
        EXPECT_DOUBLE_EQ(transform[5], -1.0 / height);
        unsigned char pixel = 0;
        ASSERT_EQ(GDALRasterIO(GDALGetRasterBand(output.get(), 1), GF_Read, 0, 0, 1, 1,
                               &pixel, 1, 1, GDT_Byte, 0, 0),
                  CE_None);
        EXPECT_EQ(pixel, 42);
        output.reset();
        prepared.reset();
        EXPECT_FALSE(std::filesystem::exists(output_directory));
        EXPECT_TRUE(std::filesystem::is_regular_file(source_path));
    }

    std::stop_source cancelled;
    cancelled.request_stop();
    EXPECT_FALSE(prepare_imagery(asset, cancelled.get_token()));
}
} // namespace
