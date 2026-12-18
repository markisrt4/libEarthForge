#include "../globe.hpp"
#include <numbers>
#include <osgEarth/Common>
#include <osgEarth/GeoData>
#include <osgEarth/MapNode>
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
    return detail::globe(std::move(credit), map.get(), world, embedded);
}
} // namespace earthforge
