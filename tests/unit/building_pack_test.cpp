#include "../fixtures/building.hpp"
#include "earthforge/datasets/building_pack.hpp"
#include <fstream>
#include <gtest/gtest.h>
TEST(BuildingPack, LoadsBuildingGeometry) {
    namespace fs = std::filesystem;
    const fs::path root = EARTHFORGE_BUILDING_ROOT;
    earthforge::fixtures::write_building(root);
    auto tile = earthforge::load_building_tile(root, "example", "cell");
    ASSERT_FALSE((!tile || tile->content.size() != 2 || tile->content[0].paths.size() != 2))
        << "case 1";
    const auto& part = std::get<earthforge::BuildingFeature>(tile->content[0].data);
    ASSERT_FALSE((part.minimum_height_m != 3 || part.height_m != 12 || part.elevation_m ||
                  std::get<earthforge::BuildingFeature>(tile->content[1].data).height_m))
        << "case 2";
    ASSERT_FALSE((earthforge::load_building_tile(root, "example", "missing"))) << "case 3";
}
