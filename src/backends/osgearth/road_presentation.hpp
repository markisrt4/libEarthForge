#pragma once
#include "../../layers/road_paint.hpp"
#include <array>
#include <string>
#include <osg/NodeCallback>
#include <osgEarth/LineDrawable>
#include <osgEarth/Style>
#include <osgEarth/VirtualProgram>
#include <osgUtil/CullVisitor>

namespace earthforge::detail {
inline constexpr std::array road_order{MapFeature::paths, MapFeature::service,
                                       MapFeature::residential, MapFeature::secondary,
                                       MapFeature::primary, MapFeature::freeway};

inline std::string road_prefix(MapFeature kind) {
    return "road_" + std::to_string(static_cast<int>(kind)) + "_";
}

inline std::string road_key(MapFeature kind, unsigned level) {
    return road_prefix(kind) + std::to_string(level);
}

// The viewer culls the main scene before the drape pass on the same thread.
// Keep the ECEF translation in double precision until the two views cancel.
struct RoadView final : osg::NodeCallback {
    osg::Matrixd world_to_pixels;
    osg::ref_ptr<osg::Uniform> widths =
        new osg::Uniform(osg::Uniform::FLOAT, "ef_roadWidths", road_order.size());

    RoadView() { update(0); }

    void project(const osg::Matrixd& model_view, const osg::Matrixd& projection,
                 double width_px, double height_px) {
        world_to_pixels = model_view * projection * osg::Matrixd::scale(width_px, height_px, 1.0);
    }

    void update(double zoom) {
        if (!std::isfinite(zoom))
            return;
        for (unsigned i = 0; i < road_order.size(); ++i)
            widths->setElement(i, static_cast<float>(road_paint(road_order[i], zoom, nullptr).width_px));
    }

    void operator()(osg::Node* node, osg::NodeVisitor* nv) override {
        auto* cv = dynamic_cast<osgUtil::CullVisitor*>(nv);
        if (auto* vp = cv ? cv->getViewport() : nullptr)
            project(*cv->getModelViewMatrix(), *cv->getProjectionMatrix(), vp->width(), vp->height());
        traverse(node, nv);
    }
};

struct RoadDrapeView final : osg::NodeCallback {
    osg::ref_ptr<RoadView> view;
    osg::ref_ptr<osg::Uniform> pixels = new osg::Uniform("ef_roadPixels", osg::Matrixf());

    explicit RoadDrapeView(RoadView* main) : view(main) {}

    void operator()(osg::Node* node, osg::NodeVisitor* nv) override {
        auto* cv = dynamic_cast<osgUtil::CullVisitor*>(nv);
        if (cv)
            pixels->set(osg::Matrixf(osg::Matrixd::inverse(*cv->getModelViewMatrix()) *
                                     view->world_to_pixels));
        traverse(node, nv);
    }
};

// Bracket LineDrawable's vertex_clip function. Let the native shader compute
// endpoints, near-plane handling and limited miters in viewer pixels. Only
// the resulting lateral displacement goes back into the drape projection.
inline void install_road_projection(osg::StateSet* state) {
    using VP = osgEarth::VirtualProgram;
    auto* program = VP::getOrCreate(state);
    state->addUniform(new osg::Uniform("ef_nativeWidth", 0.f));
    program->setFunction("ef_roadBegin", R"glsl(
        uniform vec3 oe_Camera;
        uniform mat4 ef_roadPixels;
        uniform float ef_nativeWidth;
        vec4 oe_LineDrawable_prevView;
        vec4 oe_LineDrawable_nextView;
        vec4 ef_drapeCenter;
        vec4 ef_mainCenter;

        void ef_roadBegin(inout vec4 clip) {
            ef_drapeCenter = clip;
            ef_mainCenter = ef_roadPixels * (gl_ModelViewMatrix * gl_Vertex);
            if (ef_nativeWidth <= 0.0 || ef_mainCenter.w <= 1e-4) return;
            // Native extrusion multiplies NDC by oe_Camera.xy / 2.
            mat4 screen = ef_roadPixels;
            screen[0].xy /= oe_Camera.xy;
            screen[1].xy /= oe_Camera.xy;
            screen[2].xy /= oe_Camera.xy;
            screen[3].xy /= oe_Camera.xy;
            mat4 adjacent = inverse(gl_ProjectionMatrix) * screen;
            oe_LineDrawable_prevView = adjacent * oe_LineDrawable_prevView;
            oe_LineDrawable_nextView = adjacent * oe_LineDrawable_nextView;
            clip = ef_mainCenter;
            clip.xy /= oe_Camera.xy;
        }
    )glsl", VP::LOCATION_VERTEX_CLIP, -1.0f);
    program->setFunction("ef_roadEnd", R"glsl(
        uniform vec3 oe_Camera;
        uniform float oe_dpr = 1.0;
        uniform mat4 ef_roadPixels;
        uniform float ef_roadWidths[6];
        uniform int ef_roadRank;
        uniform float ef_nativeWidth;
        vec4 ef_drapeCenter;
        vec4 ef_mainCenter;

        void ef_roadEnd(inout vec4 clip) {
            if (ef_nativeWidth <= 0.0 || ef_mainCenter.w <= 1e-4) return;
            vec2 delta = (clip.xy - ef_mainCenter.xy / oe_Camera.xy) * oe_Camera.xy;
            clip = ef_drapeCenter;
            delta *= ef_roadWidths[ef_roadRank] / (ef_nativeWidth * oe_dpr);
            // Solve the perspective divide on the local drape-view XY plane.
            vec2 target = (ef_mainCenter.xy + delta) / ef_mainCenter.w;
            mat2 basis = mat2(ef_roadPixels[0].xy - target * ef_roadPixels[0].w,
                              ef_roadPixels[1].xy - target * ef_roadPixels[1].w);
            if (abs(determinant(basis)) < 1e-6) return;
            vec2 shift = inverse(basis) * delta;
            vec4 moved = clip + gl_ProjectionMatrix * vec4(shift, 0.0, 0.0);
            if (moved.w > 1e-4) clip.xy = moved.xy * (clip.w / moved.w);
        }
    )glsl", VP::LOCATION_VERTEX_CLIP, 2.0f);
}

// Style groups are independent of the number of strips left after batching.
inline void present_roads(osg::Node& node, int rank = -1) {
    if (auto* style = dynamic_cast<osgEarth::StyleGroup*>(&node)) {
        for (unsigned i = 0; i < road_order.size(); ++i) {
            if (style->getName().starts_with(road_prefix(road_order[i])))
                rank = static_cast<int>(i);
        }
    }
    if (auto* lines = dynamic_cast<osgEarth::LineGroup*>(&node)) {
        if (rank < 0 || !lines->getNumChildren())
            return;
        auto* line = dynamic_cast<osgEarth::LineDrawable*>(lines->getChild(0));
        if (!line || !line->getUseGPU())
            return;
        // Mirror the pinned LineDrawable.glsl quantization before applying
        // the fractional shared width. Each style emits a single stroke.
        const float width = std::max(0.5f, std::floor(float(line->getLineWidth()) +
                                                       (line->getLineSmooth() ? 1.f : 0.f)));
        auto* state = lines->getOrCreateStateSet();
        state->addUniform(new osg::Uniform("ef_nativeWidth", width));
        state->addUniform(new osg::Uniform("ef_roadRank", rank));
        // Keep class bins nested inside DrapingCamera's protected traversal bin.
        state->setRenderBinDetails(20 + rank, "TraversalOrderBin",
                                   osg::StateSet::OVERRIDE_PROTECTED_RENDERBIN_DETAILS);
        return;
    }
    if (auto* group = node.asGroup())
        for (unsigned i = 0; i < group->getNumChildren(); ++i)
            present_roads(*group->getChild(i), rank);
}
} // namespace earthforge::detail
