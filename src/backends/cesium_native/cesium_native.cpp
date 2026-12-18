#include "../globe.hpp"
#include <CesiumGeospatial/Cartographic.h>
#include <CesiumGeospatial/Ellipsoid.h>
#include <numbers>
#include <osg/Geode>
#include <osg/Geometry>
#include <utility>

namespace earthforge {
namespace {
osg::Vec3d world(GeographicPoint point, double height_m) {
    const auto result = CesiumGeospatial::Ellipsoid::WGS84.cartographicToCartesian(
        CesiumGeospatial::Cartographic(point.longitude_rad, point.latitude_rad, height_m));
    return {result.x, result.y, result.z};
}
} // namespace
std::unique_ptr<RendererIf> make_cesium_native(CreditSink credit, bool embedded) {
    osg::ref_ptr<osg::Geode> surface = new osg::Geode;
    osg::ref_ptr<osg::Geometry> mesh = new osg::Geometry;
    auto* vertices = new osg::Vec3Array;
    mesh->setVertexArray(vertices);
    constexpr int bands = 180;
    constexpr double step_rad = std::numbers::pi / bands;
    for (int row = -bands / 2; row < bands / 2; ++row) {
        const int first = static_cast<int>(vertices->size());
        for (int col = -bands; col <= bands; ++col) {
            for (int y : {row + 1, row}) {
                const auto p = world({col * step_rad, y * step_rad}, 0);
                vertices->push_back(osg::Vec3(p.x(), p.y(), p.z()));
            }
        }
        mesh->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLE_STRIP, first, (2 * bands + 1) * 2));
    }
    auto* colors = new osg::Vec4Array;
    colors->push_back(osg::Vec4(0.09f, 0.16f, 0.22f, 1));
    mesh->setColorArray(colors, osg::Array::BIND_OVERALL);
    mesh->getOrCreateStateSet()->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    surface->addDrawable(mesh.get());
    return detail::globe(std::move(credit), surface.get(), world, embedded);
}
} // namespace earthforge
