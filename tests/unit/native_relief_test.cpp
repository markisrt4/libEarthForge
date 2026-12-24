#include "../../src/backends/osgearth/terrain_layer.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <limits>
#include <osg/ComputeBoundsVisitor>
#include <osg/observer_ptr>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/Transform>
#include <osgUtil/IntersectionVisitor>
#include <osgUtil/LineSegmentIntersector>
#include <osgEarth/CachePolicy>
#include <osgEarth/Common>
#include <osgEarth/MapNode>
#include <osgEarth/TerrainEngineNode>

namespace {
class MeshInspection final : public osg::NodeVisitor {
  public:
    MeshInspection() : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {
        setNodeMaskOverride(~0u);
    }
    void apply(osg::Node& node) override {
        std::cerr << "REX node class=" << node.className()
                  << " mask=" << node.getNodeMask() << '\n';
        traverse(node);
    }
    void apply(osg::Drawable& drawable) override {
        std::cerr << "REX drawable class=" << drawable.className() << '\n';
        const auto matrix = osg::computeLocalToWorld(getNodePath());
        const auto* geometry = drawable.asGeometry();
        if (geometry) {
            const auto* vertices = geometry->getVertexArray();
            std::cerr << "REX drawable vertices=" << (vertices ? vertices->getNumElements() : 0)
                      << " primitive_sets=" << geometry->getNumPrimitiveSets()
                      << " mask=" << drawable.getNodeMask() << '\n';
            for (unsigned j = 0; j < geometry->getNumPrimitiveSets(); ++j) {
                const auto* primitive = geometry->getPrimitiveSet(j);
                std::cerr << "REX primitive mode=" << primitive->getMode()
                          << " indices=" << primitive->getNumIndices() << '\n';
            }
            if (const auto* points = dynamic_cast<const osg::Vec3Array*>(vertices)) {
                double nearest = std::numeric_limits<double>::infinity();
                osg::Vec3d closest;
                for (const auto& vertex : *points) {
                    const osg::Vec3d world = osg::Vec3d(vertex) * matrix;
                    const double distance = (world - target).length2();
                    if (distance < nearest) {
                        nearest = distance;
                        closest = world;
                    }
                }
                std::cerr << "REX nearest vertex distance_m=" << std::sqrt(nearest)
                          << " world=" << closest.x() << ',' << closest.y() << ','
                          << closest.z() << '\n';
            }
        }
        traverse(drawable);
    }
    osg::Vec3d target;
};
} // namespace

TEST(NativeRelief, BuildsElevationModel) {
    namespace fs = std::filesystem;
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
    ASSERT_FALSE((layer->open().isError())) << "case 1";
    const osgEarth::TileKey key(10, 1024, 511, layer->getProfile());
    const osgEarth::TileKey outside(10, 1100, 511, layer->getProfile());
    ASSERT_FALSE((layer->getBestAvailableTileKey(outside).valid())) << "case 8";
    const auto original = layer->createHeightField(key);
    ASSERT_FALSE(
        (!original.valid() || std::abs(original.getHeightField()->getHeight(16, 20) - 2400) > 0.01))
        << "case 2";
    const auto revision = layer->getRevision();
    layer->set_scale(5);
    const auto raised = layer->createHeightField(key);
    ASSERT_FALSE((layer->getRevision() == revision || !raised.valid() ||
                  std::abs(raised.getHeightField()->getHeight(16, 20) - 12000) > 0.1 ||
                  std::abs(original.getHeightField()->getHeight(16, 20) - 2400) > 0.01))
        << "case 3";
    layer->setVisible(false);
    ASSERT_FALSE((layer->isOpen())) << "case 4";
    layer->setVisible(true);
    ASSERT_FALSE((!layer->isOpen())) << "case 5";
    layer->cancel();
    layer->dirty();
    ASSERT_FALSE((layer->createHeightField(key).valid())) << "case 6";
    layer->close();
    layer = nullptr;
    ASSERT_FALSE((observer.valid())) << "case 7";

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
    ASSERT_FALSE((!map->open() || !map->getTerrain() || !layer->isOpen())) << "case 9";
    // The live root mesh must intersect even before the regional LOD pages in.
    double root_hae = 0;
    ASSERT_FALSE((!map->getTerrain()->getHeight(key.getProfile()->getSRS(), 0.087890625,
                                                0.10986328125, nullptr, &root_hae) ||
                  !std::isfinite(root_hae)))
        << "case 12";
    auto* engine = map->getTerrainEngine();
    osg::ref_ptr<osgEarth::TerrainTileModel> model =
        engine->createTileModel(map->getMap(), key, osgEarth::CreateTileManifest{}, nullptr);
    ASSERT_FALSE((!model || !model->elevation.heightField)) << "case 10";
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
    const auto col = (hf->getNumColumns() - 1) / 2;
    const auto row = (hf->getNumRows() - 1) * 5 / 8;
    const double summit = hf->getHeight(col, row);
    std::cerr << "REX resampled summit_m=" << summit << '\n';
    EXPECT_NEAR(summit, 2400.0, 5.0);
    if (mesh) {
        const auto* srs = key.getProfile()->getSRS();
        const auto* ecef = srs->getGeocentricSRS();
        osg::Vec3d start(0.087890625, 0.10986328125, 20000);
        osg::Vec3d end(0.087890625, 0.10986328125, -20000);
        if (srs->transform(start, ecef, start) && srs->transform(end, ecef, end)) {
            osg::ref_ptr<osgUtil::LineSegmentIntersector> ray =
                new osgUtil::LineSegmentIntersector(start, end);
            ray->setPrecisionHint(osgUtil::Intersector::USE_DOUBLE_CALCULATIONS);
            ray->setIntersectionLimit(osgUtil::Intersector::LIMIT_NEAREST);
            osgUtil::IntersectionVisitor visitor(ray.get());
            visitor.setNodeMaskOverride(~0u);
            mesh->accept(visitor);
            std::cerr << "REX short double ray hit=" << ray->containsIntersections();
            if (ray->containsIntersections()) {
                auto point = ray->getFirstIntersection().getWorldIntersectPoint();
                double short_hae = 0;
                srs->transformFromWorld(point, point, &short_hae);
                std::cerr << " hae=" << short_hae;
            }
            std::cerr << '\n';
        } else {
            ADD_FAILURE() << "Cannot transform diagnostic ray to ECEF";
        }
        // Probe triangle interiors as well as the exact shared summit vertex.
        for (const double offset : {0.0, 0.0001, -0.0001, 0.001, -0.001}) {
            double probe_hae = 0;
            const bool probe_hit = map->getTerrain()->getHeight(
                mesh.get(), srs, 0.087890625 + offset,
                0.10986328125 + offset * 0.5, nullptr, &probe_hae);
            std::cerr << "REX probe offset_deg=" << offset << " hit=" << probe_hit
                      << " hae=" << probe_hae << '\n';
        }
        MeshInspection inspection;
        inspection.target.set(0.087890625, 0.10986328125, 2400);
        if (srs->transform(inspection.target, ecef, inspection.target))
            mesh->accept(inspection);
        osg::ComputeBoundsVisitor bounds;
        mesh->accept(bounds);
        const auto box = bounds.getBoundingBox();
        std::cerr << "REX bounds valid=" << box.valid() << " min=" << box.xMin() << ','
                  << box.yMin() << ',' << box.zMin() << " max=" << box.xMax() << ',' << box.yMax()
                  << ',' << box.zMax() << '\n';
    }
    ASSERT_FALSE((!hit || !std::isfinite(hae) || std::abs(hae - 2400) > 5)) << "case 11";
}
