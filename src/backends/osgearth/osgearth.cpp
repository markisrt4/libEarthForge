#include "../globe.hpp"
#include <numbers>
#include <osgEarth/Common>
#include <osgEarth/GeoData>
#include <osgEarth/MapNode>
#include <osgEarth/GLUtils>
#include <osgDB/ReadFile>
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
    osgEarth::GLUtils::setGlobalDefaults(map->getOrCreateStateSet());
    return detail::globe(std::move(credit), root.get(), world, embedded, true);
}
} // namespace earthforge
