#include "earthforge/geometry/antimeridian.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include "earthforge/scene/scene.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace earthforge {
std::optional<FeatureHit> Scene::pick(ScreenPoint cursor, const ProjectPoint& project,
                                      double tolerance_px) const {
    if (!project || !std::isfinite(cursor.x_px) || !std::isfinite(cursor.y_px) ||
        !std::isfinite(tolerance_px) || tolerance_px < 0)
        throw std::invalid_argument("Invalid pick query");
    std::optional<FeatureHit> hit;
    auto consider = [&](Layer layer, std::string_view id, std::span<const GeographicPoint> vertices,
                        double width_px, double height_m) {
        if (hit && layout_.rank(hit->layer) > layout_.rank(layer))
            return;
        double best = std::numeric_limits<double>::infinity();
        std::optional<ScreenPoint> previous;
        for (const auto& vertex : vertices) {
            auto point = project(vertex, height_m);
            if (!point || !std::isfinite(point->x_px) || !std::isfinite(point->y_px)) {
                previous.reset();
                continue;
            }
            if (previous || vertices.size() == 1) {
                const auto a = previous.value_or(*point);
                const double dx = point->x_px - a.x_px, dy = point->y_px - a.y_px;
                const double x = cursor.x_px - a.x_px, y = cursor.y_px - a.y_px;
                const double length2 = dx * dx + dy * dy;
                const double t =
                    length2 > 0 ? std::clamp((x * dx + y * dy) / length2, 0.0, 1.0) : 0;
                best = std::min(best, std::hypot(x - t * dx, y - t * dy));
            }
            previous = point;
        }
        if (best <= width_px / 2 + tolerance_px)
            hit = FeatureHit{layer, std::string(id), best};
    };
    if (layout_.visible(Layer::boundaries)) {
        for (const auto& region : boundaries_.snapshot().regions)
            for (const auto& path : region.paths)
                for (const auto& line : split_antimeridian(path))
                    consider(Layer::boundaries, region.name, line,
                             boundary_style(region.kind, region.emphasized).width_px, 0);
    }
    for (const auto& p : overlay_primitives(overlays_, layout_)) {
        if (p.vertices.size() == 1)
            consider(p.layer, p.id, p.vertices, p.size_px, p.height_m);
        else
            for (const auto& line : split_antimeridian(p.vertices))
                consider(p.layer, p.id, line, p.size_px, p.height_m);
    }
    return hit;
}
std::optional<FeatureHit> Scene::hover(ScreenPoint cursor, const ProjectPoint& project) {
    auto hit = pick(cursor, project);
    if (hit && hit->layer == Layer::pois)
        overlays_.hover(hit->id);
    else
        overlays_.hover({});
    return hit;
}
} // namespace earthforge
