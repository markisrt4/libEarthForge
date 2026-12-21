#include "../../src/backends/osgearth/terrain_layer.hpp"
#include "../failure.hpp"
#include <fstream>
#include <osg/observer_ptr>
#include <osgEarth/CachePolicy>
#include <osgEarth/Common>

int main() {
    namespace fs = std::filesystem;
    using earthforge::test_failure;
    osgEarth::initialize();
    const fs::path root = "fixtures/peak/map-packs/peak-terrain-active";
    fs::create_directories(root);
    // Global-geodetic LOD 10, tile (1024,511). North-biased summit catches row inversion.
    std::ofstream(root / "manifest.json")
        << R"({"schema":1,"attribution":"Synthetic","bounds_deg":[0,0,0.17578125,0.17578125]})";
    {
        std::ofstream grid(root / "terrain.json");
        grid << R"({"vertical_datum":"WGS84 ellipsoid","width":33,"height":33,"heights_m":[)";
        for (int row = 0; row < 33; ++row)
            for (int col = 0; col < 33; ++col) {
                const int radius = std::abs(row - 12) + std::abs(col - 16);
                grid << (row || col ? "," : "") << std::max(0, 2400 - 600 * radius);
            }
        grid << "]}";
    }
    osg::ref_ptr<earthforge::detail::TerrainLayer> layer = new earthforge::detail::TerrainLayer;
    osg::observer_ptr<earthforge::detail::TerrainLayer> observer(layer.get());
    layer->setCachePolicy(osgEarth::CachePolicy::NO_CACHE);
    layer->set_source(earthforge::open_terrain_pack(root, "peak"));
    if (layer->open().isError())
        return test_failure(1);
    const osgEarth::TileKey key(10, 1024, 511, layer->getProfile());
    const auto original = layer->createHeightField(key);
    if (!original.valid() || std::abs(original.getHeightField()->getHeight(16, 20) - 2400) > 0.01)
        return test_failure(2);
    const auto revision = layer->getRevision();
    layer->set_scale(5);
    const auto raised = layer->createHeightField(key);
    if (layer->getRevision() == revision || !raised.valid() ||
        std::abs(raised.getHeightField()->getHeight(16, 20) - 12000) > 0.1 ||
        std::abs(original.getHeightField()->getHeight(16, 20) - 2400) > 0.01)
        return test_failure(3);
    layer->setVisible(false);
    if (layer->isOpen())
        return test_failure(4);
    layer->setVisible(true);
    if (!layer->isOpen())
        return test_failure(5);
    layer->cancel();
    layer->dirty();
    if (layer->createHeightField(key).valid())
        return test_failure(6);
    layer->close();
    layer = nullptr;
    if (observer.valid())
        return test_failure(7);
}
