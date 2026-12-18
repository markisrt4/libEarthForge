#pragma once
#include "globe.hpp"
#include "earthforge/layers/geographic_style.hpp"
#include <osg/Depth>
#include <osg/Geode>
#include <osg/Geometry>
#include <osgUtil/Tessellator>

namespace earthforge::detail {
// Use the target globe's projection. Odd winding preserves courtyard holes.
/** @brief Tessellate a projected building with odd winding for courtyard holes.
 * @param target Destination geode retaining the mesh.
 * @param project WGS84 to Earth-centered metres.
 * @param draw Borrowed building geometry and paint.
 * @param bin Render order for this mesh.
 */
inline void building_mesh(osg::Geode& target, Project project, const GeographicDraw& draw,
                          int bin) {
    const auto& b = std::get<BuildingFeature>(draw.feature->data);
    const double ground = b.elevation_m.value_or(0);
    const double base = ground + b.minimum_height_m;
    const double roof = draw.extrude ? ground + *b.height_m : ground + 0.5;
    auto surface = [&](bool wall) {
        osg::ref_ptr<osg::Geometry> mesh = new osg::Geometry;
        auto* vertices = new osg::Vec3Array;
        mesh->setVertexArray(vertices);
        for (const auto& path : draw.feature->paths) {
            const int start = static_cast<int>(vertices->size());
            auto vertex = [&](GeographicPoint p, double h) {
                const auto xyz = project(p, h);
                vertices->push_back(osg::Vec3(xyz.x(), xyz.y(), xyz.z()));
            };
            for (std::size_t i = 0; i < path.size(); ++i) {
                if (wall)
                    vertex(path[i], base);
                if (wall || i + 1 < path.size())
                    vertex(path[i], roof);
            }
            mesh->addPrimitiveSet(new osg::DrawArrays(wall ? GL_TRIANGLE_STRIP : GL_POLYGON, start,
                                                      static_cast<int>(vertices->size()) - start));
        }
        if (!wall) {
            osg::ref_ptr<osgUtil::Tessellator> tess = new osgUtil::Tessellator;
            tess->setTessellationType(osgUtil::Tessellator::TESS_TYPE_GEOMETRY);
            tess->setWindingType(osgUtil::Tessellator::TESS_WINDING_ODD);
            tess->retessellatePolygons(*mesh);
        }
        auto* color = new osg::Vec4Array;
        const float scale = (wall ? 0.75f : 1.f) / 255.f;
        color->push_back(osg::Vec4((draw.rgb >> 16) * scale, ((draw.rgb >> 8) & 255) * scale,
                                   (draw.rgb & 255) * scale, draw.opacity));
        mesh->setColorArray(color, osg::Array::BIND_OVERALL);
        auto* state = mesh->getOrCreateStateSet();
        state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        state->setMode(GL_BLEND, osg::StateAttribute::ON);
        state->setAttributeAndModes(new osg::Depth(osg::Depth::LEQUAL, 0, 1, draw.opacity >= 1));
        state->setRenderBinDetails(bin, "RenderBin");
        target.addDrawable(mesh.get());
    };
    if (draw.extrude)
        surface(true);
    surface(false);
}
} // namespace earthforge::detail
