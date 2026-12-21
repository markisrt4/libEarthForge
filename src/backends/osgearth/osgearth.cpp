#include "../globe.hpp"
#include "imagery_layers.hpp"
#include "imagery_prepare.hpp"
#include "imagery_stream.hpp"
#include "terrain_layer.hpp"
#include <osgEarth/CachePolicy>
#include "earthforge/datasets/imagery_catalog.hpp"
#include "earthforge/datasets/residency_coordinator.hpp"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <osgDB/ReadFile>
#include <osgEarth/Common>
#include <osgEarth/GLUtils>
#include <osgEarth/GeoData>
#include <osgEarth/Map>
#include <osgEarth/MapNode>
#include <osgEarth/VisibleLayer>
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace {
osg::Vec3d world(GeographicPoint point, double height_m) {
    constexpr double degrees = 180 / std::numbers::pi;
    const osgEarth::GeoPoint geo(osgEarth::SpatialReference::get("wgs84"),
                                 point.longitude_rad * degrees, point.latitude_rad * degrees,
                                 height_m);
    osg::Vec3d result;
    if (!geo.toWorld(result))
        throw std::runtime_error("osgEarth projection failed");
    return result;
}
} // namespace
std::unique_ptr<RendererIf> make_osgearth(CreditSink credit, bool embedded) {
    osgEarth::initialize();
    osg::ref_ptr<osgEarth::MapNode> map = new osgEarth::MapNode;
    if (!map->open())
        throw std::runtime_error("osgEarth map failed to open");
    return detail::globe(std::move(credit), map.get(), world, embedded, true);
}
std::unique_ptr<RendererIf> make_osgearth_scene(CreditSink credit, std::string scene_path,
                                                bool embedded) {
    osgEarth::initialize();
    auto root = osgDB::readRefNodeFile(scene_path);
    auto* map = root ? osgEarth::MapNode::findMapNode(root.get()) : nullptr;
    if (!map || !map->open())
        throw std::runtime_error("Unable to open osgEarth scene: " + scene_path);
    auto toggle = [map](unsigned index) {
        if (index >= map->getMap()->getNumLayers())
            return false;
        auto* layer = dynamic_cast<osgEarth::VisibleLayer*>(map->getMap()->getLayerAt(index));
        if (!layer)
            return false;
        layer->setVisible(!layer->getVisible());
        std::cerr << "EarthForge layer " << index + 1 << ": " << layer->getName()
                  << " visible=" << layer->getVisible() << '\n';
        return true;
    };
    for (unsigned i = 0; i < map->getMap()->getNumLayers(); ++i)
        std::cerr << "EarthForge layer " << i + 1 << ": " << map->getMap()->getLayerAt(i)->getName()
                  << '\n';
    auto layers = [map]() {
        std::vector<NativeLayerState> result;
        for (unsigned i = 0; i < map->getMap()->getNumLayers(); ++i) {
            auto* layer = map->getMap()->getLayerAt(i);
            if (!layer)
                continue;
            auto* visible = dynamic_cast<osgEarth::VisibleLayer*>(layer);
            result.push_back(
                {i, layer->getName(), visible && visible->getVisible(), visible != nullptr});
        }
        return result;
    };
    return detail::globe(std::move(credit), root.get(), world, embedded, true, toggle, layers);
}
std::unique_ptr<RendererIf> make_osgearth_assets(CreditSink credit, std::string root,
    double latitude, double longitude, double zoom, bool embedded, MemoryProfile profile, bool enable_terrain, HeightConversion convert, double exaggeration) {
    if (!std::isfinite(exaggeration) || exaggeration < 1 || exaggeration > 10)
        throw std::invalid_argument("Terrain exaggeration must be between 1 and 10");
    if (!profile.imagery_bytes || !profile.terrain_workers || !profile.node_workers ||
        !profile.merges_per_frame)
        throw std::invalid_argument("Invalid memory profile");
    (void)latitude;
    (void)longitude;
    (void)zoom;
    osgEarth::initialize();
    osgEarth::MapNode::Options options;
    options.nodePagerConcurrency() = profile.node_workers;
    osgEarth::TerrainOptions terrain;
    terrain.concurrency() = profile.terrain_workers;
    terrain.mergesPerFrame() = profile.merges_per_frame;
    options.terrain() = terrain;
    osg::ref_ptr<osgEarth::MapNode> map = new osgEarth::MapNode(options);
    if (!map->open())
        throw std::runtime_error("Asset map failed to open");
    std::cerr << "EarthForge pager terrain_workers=" << profile.terrain_workers
              << " node_workers=" << profile.node_workers
              << " merges_per_frame=" << profile.merges_per_frame << '\n';
    auto stream = std::make_shared<detail::ImageryStream>(
        discover_imagery(root), *map->getMap(), profile.imagery_bytes);
    std::string terrain_credit;
    osg::ref_ptr<detail::TerrainLayer> elevation;
    if (enable_terrain) {
        auto provider = discover_terrain(root, std::move(convert));
        terrain_credit = provider->source_attribution();
        if (!terrain_credit.empty()) {
            elevation = new detail::TerrainLayer;
            elevation->setName("Terrain elevation");
            elevation->setCachePolicy(osgEarth::CachePolicy::NO_CACHE);
            elevation->set_source(std::move(provider), exaggeration);
            if (elevation->open().isError())
                throw std::runtime_error("EarthForge elevation layer failed to open");
            map->getMap()->addLayer(elevation.get());
            std::cerr << "EarthForge strict ellipsoid terrain enabled exaggeration=" << exaggeration << '\n';
        } else {
            std::cerr << "EarthForge no regional terrain packs discovered\n";
        }
    }
    auto toggle = [map, elevation](unsigned index) {
        if (index >= map->getMap()->getNumLayers())
            return false;
        auto* layer = map->getMap()->getLayerAt(index);
        if (!elevation || layer != elevation.get())
            return false;
        elevation->setVisible(!elevation->getVisible());
        return true;
    };
    auto enumerate = [map, elevation]() {
        std::vector<NativeLayerState> result;
        for (unsigned i = 0; i < map->getMap()->getNumLayers(); ++i) {
            auto* layer = map->getMap()->getLayerAt(i);
            auto* visible = dynamic_cast<osgEarth::VisibleLayer*>(layer);
            if (layer)
                result.push_back({i, layer->getName(), visible && visible->getVisible(), layer == elevation.get()});
        }
        return result;
    };
    auto attributed = [credit = std::move(credit), stream, terrain_credit](std::string_view value) {
        if (credit) {
            std::string attribution = stream->attribution();
            for (const auto part : {std::string_view(terrain_credit), value}) {
                if (!part.empty()) {
                    if (!attribution.empty())
                        attribution += " | ";
                    attribution += part;
                }
            }
            credit(attribution);
        }
    };
    auto update = [stream](const MapCamera& pose, Viewport viewport) { stream->update(pose, viewport); };
    return detail::globe(std::move(attributed), map.get(), world, embedded, true, toggle, enumerate,
                         update, [elevation](GeographicPoint point, unsigned level) -> std::optional<double> {
                             if (!elevation || !elevation->getVisible())
                                 return 0.0;
                             return elevation->height_at(point, level);
                         });
}
} // namespace earthforge
