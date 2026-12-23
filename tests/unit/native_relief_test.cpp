#include "../../src/backends/osgearth/terrain_layer.hpp"
#include "../failure.hpp"
#include <fstream>
#include <iostream>
#include <osg/ComputeBoundsVisitor>
#include <osg/observer_ptr>
#include <osgEarth/CachePolicy>
#include <osgEarth/Common>
#include <osgEarth/MapNode>
#include <osgEarth/TerrainEngineNode>

int main() {
    namespace fs = std::filesystem;
    using earthforge::test_failure;
    osgEarth::initialize();
    const fs::path fixture = EARTHFORGE_RELIEF_FIXTURE;
    const fs::path root = fixture / "map-packs/peak-terrain-active";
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
    const osgEarth::TileKey outside(10, 1100, 511, layer->getProfile());
    if (layer->getBestAvailableTileKey(outside).valid())
        return test_failure(8);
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

    // Exercise the map's elevation pool and REX triangles without a window or asynchronous paging.
    osgEarth::MapNode::Options options;
    osgEarth::TerrainOptions terrain;
    terrain.tileSize() = 33;
    options.terrain() = terrain;
    osg::ref_ptr<osgEarth::MapNode> map = new osgEarth::MapNode(options);
    layer = new earthforge::detail::TerrainLayer;
    layer->setCachePolicy(osgEarth::CachePolicy::NO_CACHE);
    layer->set_source(earthforge::discover_terrain(fixture));
    map->getMap()->addLayer(layer.get());
    if (!map->open() || !map->getTerrain() || !layer->isOpen())
        return test_failure(9);
    // The live root mesh must intersect even before the regional LOD pages in.
    double root_hae = 0;
    if (!map->getTerrain()->getHeight(key.getProfile()->getSRS(), 0.087890625, 0.10986328125,
                                      nullptr, &root_hae) ||
        !std::isfinite(root_hae))
        return test_failure(12);
    auto* engine = map->getTerrainEngine();
    osg::ref_ptr<osgEarth::TerrainTileModel> model =
        engine->createTileModel(map->getMap(), key, osgEarth::CreateTileManifest{}, nullptr);
    if (!model || !model->elevation.heightField)
        return test_failure(10);
    osg::ref_ptr<osg::Node> mesh = engine->createStandaloneTile(
        model.get(), osgEarth::TerrainEngineNode::CREATE_TILE_INCLUDE_ALL, key.getLOD(), key);
    double hae = 0;
    const bool hit =
        mesh && map->getTerrain()->getHeight(mesh.get(), key.getProfile()->getSRS(), 0.087890625,
                                             0.10986328125, nullptr, &hae);
    const auto* hf = static_cast<const osg::HeightField*>(model->elevation.heightField);
    std::cerr << "REX model texture=" << bool(model->elevation.texture)
              << " grid=" << hf->getNumColumns() << 'x' << hf->getNumRows()
              << " root_hae=" << root_hae << " mesh=" << mesh.valid() << " hit=" << hit
              << " hae=" << hae << " expected=2400\n";
    if (mesh) {
        osg::ComputeBoundsVisitor bounds;
        mesh->accept(bounds);
        const auto box = bounds.getBoundingBox();
        std::cerr << "REX bounds valid=" << box.valid() << " min=" << box.xMin() << ','
                  << box.yMin() << ',' << box.zMin() << " max=" << box.xMax() << ',' << box.yMax()
                  << ',' << box.zMax() << '\n';
    }
    if (!hit || !std::isfinite(hae) || std::abs(hae - 2400) > 5)
        return test_failure(11);
}
