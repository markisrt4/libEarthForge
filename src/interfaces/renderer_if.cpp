#include "earthforge/interfaces/renderer_if.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace earthforge {
RendererIf::~RendererIf() = default;

bool RendererIf::render(Viewport viewport, const BoundaryLayer* boundaries,
                        const Overlays* overlays, const LayerLayout& layout) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto& stats = statistics_;
    stats.vertices = 0;
    auto finish = [&](RenderHealth health) {
        stats.health = health;
        stats.last_frame_s = std::chrono::duration<double>(Clock::now()-start).count();
        stats.longest_frame_s = std::max(stats.longest_frame_s, stats.last_frame_s);
        stats.geometry_bytes = stats.vertices * sizeof(GeographicPoint);
        if (health == RenderHealth::submitted) ++stats.submitted;
        else if (health == RenderHealth::unsupported) ++stats.rejected;
        else ++stats.failed;
        return health == RenderHealth::submitted;
    };
    try {
        if (!viewport.width_px || !viewport.height_px)
            throw std::invalid_argument("Empty renderer viewport");
        const auto* snapshot = boundaries && layout.visible(Layer::boundaries)
            ? &boundaries->snapshot() : nullptr;
        if (snapshot && snapshot->regions.empty()) snapshot = nullptr;
        if (snapshot && !capabilities().styled_boundaries) return finish(RenderHealth::unsupported);
        if (snapshot) for (const auto& region : snapshot->regions)
            for (const auto& path : region.paths) stats.vertices += path.size();

        if (!overlays || overlays->snapshot().route.points.empty()) {
            route_.clear();
            route_segments_.clear();
        }
        std::vector<OverlayPrimitive> primitives;
        std::vector<Polyline> storage;
        std::size_t slot = 0;
        if (overlays) for (auto p : overlay_primitives(*overlays, layout)) {
            if (!capabilities().overlay_primitives) return finish(RenderHealth::unsupported);
            if (p.vertices.size() == 1) {
                primitives.push_back(p);
                ++stats.vertices;
            } else if (p.layer == Layer::route) {
                const auto& points = overlays->snapshot().route.points;
                if (route_ != points) {
                    auto segments = split_antimeridian(points);
                    route_ = points;
                    route_segments_ = std::move(segments);
                }
                for (const auto& segment : route_segments_) {
                    p.vertices = segment;
                    stats.vertices += segment.size();
                    primitives.push_back(p);
                }
            } else {
                for (auto& line : split_antimeridian(p.vertices)) {
                    storage.push_back(std::move(line));
                    p.vertices = storage.back();
                    stats.vertices += p.vertices.size();
                    primitives.push_back(p);
                }
            }
            if (layout.rank(p.layer) < layout.rank(Layer::boundaries)) slot = primitives.size();
        }
        return finish(submit_frame(viewport, snapshot, primitives, slot)
                      ? RenderHealth::submitted : RenderHealth::unsupported);
    } catch (...) {
        finish(RenderHealth::failed);
        throw;
    }
}
}
