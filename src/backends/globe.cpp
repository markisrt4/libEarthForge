#include "globe.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include "earthforge/graphics/vehicle_marker.hpp"
#include <osg/AutoTransform>
#include <osg/BlendFunc>
#include <osg/Texture2D>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/LineStipple>
#include <osg/LineWidth>
#include <osg/Point>
#include <osg/Depth>
#include <osgViewer/Viewer>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge::detail {
namespace {
constexpr double pi = std::numbers::pi;
/** @brief Windowed globe viewer with a backend-supplied ground projection. */
class Globe final : public RendererIf, public CameraIf {
public:
    Globe(CreditSink credit, osg::ref_ptr<osg::Node> surface, Project project)
        : credit_(std::move(credit)), project_(project) {
        if (!credit_) throw std::invalid_argument("Missing globe credit sink");
        osg::ref_ptr<osg::Group> root = new osg::Group;
        root->addChild(surface.get());
        root->addChild(lines_.get());
        root->addChild(marker_.get());
        marker_->setAutoRotateMode(osg::AutoTransform::ROTATE_TO_SCREEN);
        marker_->setAutoScaleToScreen(true);
        marker_->setCullingActive(false);
        viewer_.setThreadingModel(osgViewer::Viewer::SingleThreaded);
        viewer_.setSceneData(root.get());
        viewer_.getCamera()->setClearColor({0.025f,0.04f,0.07f,1});
    }
    RendererCapabilities capabilities() const noexcept override {
        return {.styled_boundaries=true, .desktop_gl=true, .overlay_primitives=true};
    }
    CameraIf* camera() noexcept override { return this; }
    MapCamera view() const override { return pose_; }
private:
    bool apply_view(const MapCamera& pose) override {
        if (pose.zoom_level < 0 || pose.zoom_level > 15 || pose.pitch_rad > pi/3 ||
            std::abs(pose.center.latitude_rad) > 1.4844222297453324) return false;
        pose_ = pose;
        return true;
    }

    void orient(Viewport size) {
        const auto center = project_(pose_.center, 0);
        auto up = project_(pose_.center, 100) - center;
        up.normalize();
        auto east = osg::Vec3d(0,0,1) ^ up;
        east.normalize();
        const auto north = up ^ east;
        const auto forward = north * std::cos(pose_.bearing_rad) + east * std::sin(pose_.bearing_rad);
        const double pitch = pose_.pitch_rad;
        const double metres_per_px = 2*pi*6378137.0*std::cos(pose_.center.latitude_rad)
                                   / (512*std::exp2(pose_.zoom_level));
        const double range_m = size.height_px * metres_per_px / (2*std::tan(pi/8));
        const auto eye = center + (up*std::cos(pitch) - forward*std::sin(pitch))*range_m;
        auto* camera = viewer_.getCamera();
        camera->setViewMatrixAsLookAt(eye, center, forward*std::cos(pitch) + up*std::sin(pitch));
        camera->setProjectionMatrixAsPerspective(45, double(size.width_px)/size.height_px,
                                                  range_m/1000, range_m+14000000);
    }

    void draw(const BoundaryStyle& style, std::span<const Polyline> paths,
              std::span<const GeographicPoint> overlay = {}) {
        osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
        auto* vertices = new osg::Vec3Array;
        geometry->setVertexArray(vertices);
        auto add = [&](std::span<const GeographicPoint> path) {
            const int first = static_cast<int>(vertices->size());
            // Subdivide long chords so the ellipsoid does not hide the stroke.
            auto append = [&](GeographicPoint point) {
                const auto world = project_(point, 5);
                vertices->push_back(osg::Vec3(world.x(), world.y(), world.z()));
            };
            append(path.front());
            for (std::size_t i = 1; i < path.size(); ++i) {
                const auto a = path[i-1], b = path[i];
                const double dx = std::remainder(b.longitude_rad-a.longitude_rad, 2*pi);
                const double dy = b.latitude_rad-a.latitude_rad;
                const int steps = std::max(1, int(std::ceil(std::hypot(dx, dy)/0.002)));
                for (int j = 1; j < steps; ++j) {
                    const double t = double(j)/steps;
                    append({std::remainder(a.longitude_rad+t*dx, 2*pi), a.latitude_rad+t*dy});
                }
                append(b);
            }
            geometry->addPrimitiveSet(new osg::DrawArrays(path.size() == 1 ? GL_POINTS : GL_LINE_STRIP,
                first, static_cast<int>(vertices->size())-first));
        };
        for (const auto& path : paths) add(path);
        if (!overlay.empty()) add(overlay);
        auto* colors = new osg::Vec4Array;
        colors->push_back(osg::Vec4((style.rgb>>16)/255.f, ((style.rgb>>8)&255)/255.f,
                                    (style.rgb&255)/255.f, style.opacity));
        geometry->setColorArray(colors, osg::Array::BIND_OVERALL);
        auto* state = geometry->getOrCreateStateSet();
        state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        state->setMode(GL_BLEND, osg::StateAttribute::ON);
        state->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
        state->setAttributeAndModes(new osg::Depth(osg::Depth::LEQUAL, 0, 1, false));
        state->setRenderBinDetails(10 + static_cast<int>(lines_->getNumDrawables()), "RenderBin");
        if (overlay.size() == 1) state->setAttributeAndModes(new osg::Point(style.width_px));
        else state->setAttributeAndModes(new osg::LineWidth(style.width_px));
        if (overlay.empty())
            state->setAttributeAndModes(new osg::LineStipple(1, style.dash_pattern));
        lines_->addDrawable(geometry.get());
    }

    void draw_vehicle(const OverlayPrimitive& p) {
        if (!texture_) {
            osg::ref_ptr<osg::Image> image = new osg::Image;
            image->allocateImage(vehicle_icon_size_px, vehicle_icon_size_px, 1,
                                 GL_RGBA, GL_UNSIGNED_BYTE);
            const auto& pixels = vehicle_pixels();
            std::copy(pixels.begin(), pixels.end(), image->data());
            image->flipVertical();
            texture_ = new osg::Texture2D(image.get());
            texture_->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR);
        }
        marker_->setPosition(project_(p.vertices.front(), 5));
        const double rotation = pose_.bearing_rad - *p.vehicle_heading_rad;
        const float x = static_cast<float>(p.size_px*std::cos(rotation));
        const float y = static_cast<float>(p.size_px*std::sin(rotation));
        const osg::Vec3 right(x,y,0), up(-y,x,0);
        osg::ref_ptr<osg::Geode> icon = new osg::Geode;
        icon->addDrawable(osg::createTexturedQuadGeometry((right+up)*-0.5f, right, up));
        auto* state = icon->getOrCreateStateSet();
        state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        state->setTextureAttributeAndModes(0, texture_.get(), osg::StateAttribute::ON);
        state->setAttributeAndModes(new osg::BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA),
                                    osg::StateAttribute::ON);
        state->setAttributeAndModes(new osg::Depth(osg::Depth::LEQUAL, 0, 1, false));
        state->setRenderBinDetails(10 + static_cast<int>(lines_->getNumDrawables()), "RenderBin");
        marker_->addChild(icon.get());
    }

    bool submit_frame(Viewport size, const BoundarySnapshot* boundaries,
                      std::span<const OverlayPrimitive> primitives) override {
        if (size.width_px > 16384 || size.height_px > 16384 || viewer_.done()) return false;
        if (!viewer_.isRealized()) {
            viewer_.setUpViewInWindow(0, 0, size.width_px, size.height_px);
            viewer_.realize();
            if (!viewer_.isRealized()) return false;
            size_ = size;
        }
        if (size.width_px != size_.width_px || size.height_px != size_.height_px) return false;
        orient(size);
        lines_->removeDrawables(0, lines_->getNumDrawables());
        if (boundaries) for (const auto& region : boundaries->regions)
            draw(boundary_style(region.kind, region.emphasized), region.paths);
        marker_->removeChildren(0, marker_->getNumChildren());
        for (const auto& p : primitives) {
            if (p.vehicle_heading_rad) draw_vehicle(p);
            else draw({p.rgb, p.opacity, p.size_px, 0, 0xffff}, {}, p.vertices);
        }
        credit_(boundaries ? std::string_view(boundaries->attribution) : std::string_view{});
        viewer_.frame();
        return true;
    }

    CreditSink credit_;
    Project project_;
    MapCamera pose_{{}, 1, 0, 0};
    Viewport size_{};
    osg::ref_ptr<osg::Geode> lines_ = new osg::Geode;
    osg::ref_ptr<osg::AutoTransform> marker_ = new osg::AutoTransform;
    osg::ref_ptr<osg::Texture2D> texture_;
    osgViewer::Viewer viewer_;
};
}
std::unique_ptr<RendererIf> globe(CreditSink credit, osg::ref_ptr<osg::Node> surface, Project project) {
    return std::make_unique<Globe>(std::move(credit), surface, project);
}
}
