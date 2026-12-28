#pragma once
#include <osg/NodeVisitor>
#include <osgEarth/LineDrawable>
#include <osgEarth/Progress>
#include <osgUtil/Optimizer>
#include <vector>

namespace earthforge::detail {
struct RoadBatchCounts {
    unsigned lines = 0, primitives = 0, removed = 0;
};

namespace road_batch {
using Line = osgEarth::LineDrawable;
using Merge = osgUtil::Optimizer::MergeGeometryVisitor;

// Traverse through the public Node interface. At the pinned revision each
// LineDrawable traverses its one compiled geometry, including shader attributes.
struct GeometryView final : osg::NodeVisitor {
    osg::Geometry* geometry = nullptr;
    explicit GeometryView(Line& line) : NodeVisitor(TRAVERSE_ALL_CHILDREN) { traverse(line); }
    void apply(osg::Geometry& value) override { geometry = &value; }
};

inline bool compatible(const Line& a, const Line& b) {
    const auto* left = a.getStateSet();
    const auto* right = b.getStateSet();
    return a.getNodeMask() == b.getNodeMask() && a.getGPUStateSet() == b.getGPUStateSet() &&
           a.getLineWidth() == b.getLineWidth() && a.getLineSmooth() == b.getLineSmooth() &&
           a.getColor() == b.getColor() &&
           (left == right || (left && right && left->compare(*right, true) == 0));
}

// Only accept the exact native GPU strip layout emitted by our road styles.
// Each logical point consumes four slots. Keep each batch within 16-bit indices.
inline constexpr unsigned capacity = 65532;
inline bool eligible(Line& line, osg::Geometry& geometry) {
    if (!line.getUseGPU() || line.getMode() != GL_LINE_STRIP || line.getFirst() ||
        line.getCount() || line.getStipplePattern() != 0xffff || !line.getName().empty() ||
        line.getNumParents() != 1 || line.getCullCallback() || line.getUpdateCallback() ||
        line.getEventCallback() || line.getUserData() || geometry.getStateSet() ||
        geometry.getNumPrimitiveSets() != 1 || geometry.getNormalArray() ||
        geometry.getSecondaryColorArray() || geometry.getFogCoordArray() ||
        geometry.getNumTexCoordArrays())
        return false;
    const auto n = line.getNumVerts();
    if (n < 2 || n > capacity / 4)
        return false;
    const auto* elements = geometry.getPrimitiveSet(0);
    if (!elements->getDrawElements() || elements->getMode() != GL_TRIANGLES ||
        elements->getNumIndices() != (n - 1) * 6 || elements->getNumInstances() != 0)
        return false;
    auto valid = [n](const osg::Array* array) {
        return array && array->getNumElements() == n * 4 &&
               array->getBinding() == osg::Array::BIND_PER_VERTEX;
    };
    if (!valid(dynamic_cast<osg::Vec3Array*>(geometry.getVertexArray())) ||
        !valid(dynamic_cast<osg::Vec4Array*>(geometry.getColorArray())))
        return false;
    unsigned attributes = 0;
    for (unsigned i = 0; i < geometry.getNumVertexAttribArrays(); ++i) {
        auto* array = geometry.getVertexAttribArray(i);
        if (!array)
            continue;
        if ((i != unsigned(Line::PreviousVertexAttrLocation) &&
             i != unsigned(Line::NextVertexAttrLocation)) ||
            !valid(dynamic_cast<osg::Vec3Array*>(array)))
            return false;
        ++attributes;
    }
    return attributes == 2;
}

inline osg::ref_ptr<osg::DrawElementsUShort> indices(const osg::Geometry& geometry) {
    const auto* src = geometry.getPrimitiveSet(0);
    osg::ref_ptr<osg::DrawElementsUShort> copy = new osg::DrawElementsUShort(GL_TRIANGLES);
    copy->reserve(src->getNumIndices());
    for (unsigned i = 0; i < src->getNumIndices(); ++i)
        copy->push_back(static_cast<GLushort>(src->index(i)));
    return copy;
}

// Merge compiled triangles, never logical strips. The original endpoint
// neighbors, provoking vertex order and gl_VertexID modulo four survive.
// Do not call LineDrawable::dirty(), which would reconnect separate strips.
inline void append(osg::Geometry& dst, osg::Geometry& src) {
    osg::ref_ptr<osg::Geometry> part = new osg::Geometry(src);
    auto elements = indices(src);
    part->removePrimitiveSet(0);
    part->addPrimitiveSet(elements.get());
    Merge::mergeGeometry(dst, *part); // appends attributes and offsets the copied indices
    Merge::mergePrimitive(*static_cast<osg::DrawElementsUShort*>(dst.getPrimitiveSet(0)),
                          *elements);
    dst.removePrimitiveSet(1);
    dst.dirtyBound();
}

inline bool combine(osgEarth::LineGroup& group, bool enabled, RoadBatchCounts& counts,
                    osgEarth::ProgressCallback* progress) {
    std::vector<osg::ref_ptr<osg::Node>> output;
    Line* first = nullptr;
    osg::Geometry* merged = nullptr;
    unsigned used = 0;
    const unsigned size = group.getNumChildren();
    for (unsigned i = 0; i < size; ++i) {
        if (progress && progress->isCanceled())
            return false;
        auto* node = group.getChild(i);
        auto* line = dynamic_cast<Line*>(node);
        auto* geom = line ? GeometryView(*line).geometry : nullptr;
        if (line)
            ++counts.lines;
        if (geom)
            counts.primitives += geom->getNumPrimitiveSets();
        if (!enabled)
            continue;
        if (!geom || !eligible(*line, *geom)) {
            first = nullptr;
            output.emplace_back(node);
            continue;
        }
        const unsigned slots = line->getNumVerts() * 4;
        if (!first || used + slots > capacity || !compatible(*first, *line)) {
            first = line;
            merged = nullptr;
            used = slots;
            output.emplace_back(line);
            continue;
        }
        if (!merged) {
            const osg::CopyOp copy(osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_PRIMITIVES);
            osg::ref_ptr<Line> batch = new Line(*first, copy);
            merged = GeometryView(*batch).geometry;
            merged->setPrimitiveSet(0, indices(*merged).get());
            output.back() = batch.get();
        }
        append(*merged, *geom);
        output.back()->dirtyBound();
        used += slots;
        ++counts.removed;
    }
    if (enabled && output.size() < size) {
        group.removeChildren(0, size);
        for (auto& child : output)
            group.addChild(child.get());
    }
    return true;
}

// Stay inside one style bucket and local coordinate transform. Preserve
// sibling ordering and leave other drawables and the draping graph untouched.
inline bool process(osg::Node& node, bool enabled, RoadBatchCounts& counts,
                    osgEarth::ProgressCallback* progress) {
    if (auto* lines = dynamic_cast<osgEarth::LineGroup*>(&node))
        return combine(*lines, enabled, counts, progress);
    if (auto* group = node.asGroup())
        for (unsigned i = 0; i < group->getNumChildren(); ++i)
            if (!process(*group->getChild(i), enabled, counts, progress))
                return false;
    return true;
}
} // namespace road_batch
} // namespace earthforge::detail
