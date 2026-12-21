#include "../globe.hpp"
#include "imagery_layers.hpp"
#include "imagery_prepare.hpp"
#include "earthforge/datasets/imagery_catalog.hpp"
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
    double latitude, double longitude, double zoom, bool embedded) {
    auto catalog = discover_imagery(root);
    constexpr double epsilon = 0.000001;
    const AssetSelection request{
        {std::max(-180.0, longitude - epsilon), std::max(-90.0, latitude - epsilon),
         std::min(180.0, longitude + epsilon), std::min(90.0, latitude + epsilon)},
        360.0 / (256.0 * std::exp2(zoom)), 256ULL * 1024 * 1024, 1};
    const auto selected = catalog.select(DatasetKind::imagery, request);
    if (selected.empty())
        throw std::runtime_error("No imagery fits initial asset selection");
    auto prepared = std::static_pointer_cast<detail::PreparedImagery>(
        detail::prepare_imagery(*selected.front(), {}));
    if (!prepared)
        throw std::runtime_error("Imagery preparation failed");
    osgEarth::initialize();
    osg::ref_ptr<osgEarth::MapNode> map = new osgEarth::MapNode;
    auto layers = std::make_shared<detail::ImageryLayers>(*map->getMap());
    const auto& asset = *selected.front();
    if (!layers->attach(asset.id, prepared->vrt.string(), asset.attribution))
        throw std::runtime_error("Imagery attachment failed");
    if (!map->open())
        throw std::runtime_error("Asset map failed to open");
    std::cerr << "EarthForge selected imagery: " << asset.id
              << " estimated_bytes=" << asset.decoded_bytes << '\\n';
    // Retain the VRT and layer owner until the globe releases its callbacks.
    auto enumerate = [prepared, layers, map]() {
        std::vector<NativeLayerState> result;
        for (unsigned i = 0; i < map->getMap()->getNumLayers(); ++i) {
            auto* layer = map->getMap()->getLayerAt(i);
            auto* visible = dynamic_cast<osgEarth::VisibleLayer*>(layer);
            if (layer)
                result.push_back({i, layer->getName(), visible && visible->getVisible(), false});
        }
        return result;
    };
    auto attributed = [credit = std::move(credit), attribution = asset.attribution](std::string_view value) {
        if (credit)
            credit(value.empty() ? attribution : attribution + " | " + std::string(value));
    };
    return detail::globe(std::move(attributed), map.get(), world, embedded, true, {}, enumerate);
}
} // namespace earthforge
