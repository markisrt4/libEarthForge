#include "earthforge/interfaces/renderer_if.hpp"
#include "earthforge/geography/feature_model.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace earthforge {
RendererIf::~RendererIf() = default;
bool RendererIf::set_geography(std::shared_ptr<const Geography> snapshot) {
    if (snapshot && !capabilities().geography)
        return false;
    if (snapshot == geography_)
        return true;
    thresholds_.clear();
    geographic_support_ = {};
    if (snapshot)
        for (const auto& tile : snapshot->tiles())
            for (const auto& f : tile->content) {
                if (auto p = std::get_if<PoliticalFeature>(&f.data); p && p->area)
                    continue;
                auto& support = geographic_support_.at(static_cast<unsigned>(f.style()));
                support.color = support.opacity = support.visibility = true;
                if (!std::holds_alternative<BuildingFeature>(f.data))
                    support.width = true;
                thresholds_.push_back(f.minimum_zoom);
                thresholds_.push_back(f.maximum_zoom);
            }
    std::sort(thresholds_.begin(), thresholds_.end());
    thresholds_.erase(std::unique(thresholds_.begin(), thresholds_.end()), thresholds_.end());
    geography_ = std::move(snapshot);
    geographic_zoom_.reset();
    return true;
}
StyleSupport RendererIf::geographic_support(MapFeature feature) const noexcept {
    const auto i = static_cast<unsigned>(feature);
    return i < geographic_support_.size() ? geographic_support_[i] : StyleSupport{};
}
std::string RendererIf::credits(const BoundarySnapshot* snapshot) const {
    std::string result = snapshot ? snapshot->attribution : "";
    if (geography_ && !geography_->credit().empty() && result != geography_->credit()) {
        if (!result.empty())
            result += " · ";
        result += geography_->credit();
    }
    return result;
}
bool RendererIf::geography_changed(double zoom) const {
    if (!geographic_zoom_)
        return true;
    if (!geography_ || *geographic_zoom_ == zoom)
        return false;
    const double old = *geographic_zoom_;
    if (std::floor(old) != std::floor(zoom) ||
        std::upper_bound(thresholds_.begin(), thresholds_.end(), old) !=
            std::upper_bound(thresholds_.begin(), thresholds_.end(), zoom))
        return true;
    for (const auto& [f, stops] : theme_.rules())
        if (geographic_support(f).visibility && stops.upper_bound(old) != stops.upper_bound(zoom))
            return true;
    return false;
}
bool RendererIf::set_theme(Theme theme) {
    bool supported = true;
    for (const auto& [feature, stops] : theme.rules())
        for (const auto& stop : stops)
            if (!style_support(feature).accepts(stop.second))
                supported = false;
    if (geography_ && geographic_zoom_) {
        for (unsigned i = 0; i < geographic_support_.size(); ++i) {
            const auto f = static_cast<MapFeature>(i);
            if (geographic_support_[i].visibility &&
                theme.resolve(f, *geographic_zoom_) != theme_.resolve(f, *geographic_zoom_)) {
                geographic_zoom_.reset();
                break;
            }
        }
    }
    theme_ = std::move(theme);
    return supported;
}

bool RendererIf::render(Viewport viewport, const BoundaryLayer* boundaries,
                        const Overlays* overlays, const LayerLayout& layout) {
    return render_impl(viewport, boundaries, overlays, nullptr, layout);
}
bool RendererIf::render_entities(Viewport viewport, const Entities& entities,
                                 const BoundaryLayer* boundaries, const LayerLayout& layout) {
    return render_impl(viewport, boundaries, nullptr, &entities, layout);
}
bool RendererIf::render_impl(Viewport viewport, const BoundaryLayer* boundaries,
                             const Overlays* overlays, const Entities* entities,
                             const LayerLayout& layout) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto& stats = statistics_;
    stats.vertices = 0;
    auto finish = [&](RenderHealth health) {
        stats.health = health;
        stats.last_frame_s = std::chrono::duration<double>(Clock::now() - start).count();
        stats.longest_frame_s = std::max(stats.longest_frame_s, stats.last_frame_s);
        stats.geometry_bytes = stats.vertices * sizeof(GeographicPoint);
        if (health == RenderHealth::submitted)
            ++stats.submitted;
        else if (health == RenderHealth::unsupported)
            ++stats.rejected;
        else
            ++stats.failed;
        return health == RenderHealth::submitted;
    };
    try {
        if (!viewport.width_px || !viewport.height_px)
            throw std::invalid_argument("Empty renderer viewport");
        submitted_boundaries_ = boundaries && layout.visible(Layer::boundaries)
                                    ? boundaries->shared_snapshot()
                                    : nullptr;
        const auto* snapshot = submitted_boundaries_.get();
        if (snapshot && !capabilities().styled_boundaries)
            return finish(RenderHealth::unsupported);
        if (snapshot)
            for (const auto& region : snapshot->regions)
                for (const auto& path : region.paths)
                    stats.vertices += path.size();

        if (!overlays || overlays->snapshot().route.points.empty()) {
            route_.clear();
            route_segments_.clear();
        }
        std::vector<OverlayPrimitive> primitives;
        std::vector<Polyline> storage;
        std::size_t slot = 0;
        auto input = entities   ? entity_primitives(*entities, layout)
                     : overlays ? overlay_primitives(*overlays, layout)
                                : std::vector<OverlayPrimitive>{};
        if (!input.empty() && !capabilities().overlay_primitives)
            return finish(RenderHealth::unsupported);
        primitives.reserve(input.size());
        for (auto p : input) {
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
            if (layout.rank(p.layer) < layout.rank(Layer::boundaries))
                slot = primitives.size();
        }
        return finish(submit_frame(viewport, snapshot, primitives, slot)
                          ? RenderHealth::submitted
                          : RenderHealth::unsupported);
    } catch (...) {
        finish(RenderHealth::failed);
        throw;
    }
}
} // namespace earthforge
