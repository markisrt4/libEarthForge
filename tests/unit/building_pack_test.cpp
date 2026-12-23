#include "../failure.hpp"
#include "../fixtures/building.hpp"
#include "earthforge/datasets/building_pack.hpp"
#include <fstream>
int main() {
    namespace fs = std::filesystem;
    const fs::path root = "fixtures/buildings";
    earthforge::fixtures::write_building(root);
    auto tile = earthforge::load_building_tile(root, "example", "cell");
    if (!tile || tile->content.size() != 2 || tile->content[0].paths.size() != 2)
        return earthforge::test_failure(1);
    const auto& part = std::get<earthforge::BuildingFeature>(tile->content[0].data);
    if (part.minimum_height_m != 3 || part.height_m != 12 || part.elevation_m ||
        std::get<earthforge::BuildingFeature>(tile->content[1].data).height_m)
        return earthforge::test_failure(2);
    if (earthforge::load_building_tile(root, "example", "missing"))
        return earthforge::test_failure(3);
}
