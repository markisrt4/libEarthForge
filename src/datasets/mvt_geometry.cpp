#include "mvt_geometry.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <mathforge/geodesy/mercator.hpp>
#include <stdexcept>

namespace earthforge::mvt {
namespace {
using Point = std::array<double, 2>;
using Path = std::vector<Point>;
using Clock = std::chrono::steady_clock;

/** @brief Intersect an edge with an axis-aligned clipping plane.
 * @param a Start. @param b End. @param axis Coordinate index. @param edge Plane coordinate.
 * @return Intersection in tile units.
 */
Point intersection(Point a, Point b, unsigned axis, double edge) {
    const double t = (edge - a[axis]) / (b[axis] - a[axis]);
    a[axis] = edge;
    a[1 - axis] = std::lerp(a[1 - axis], b[1 - axis], t);
    return a;
}

/** @brief Clip an open representation of a closed ring against the tile.
 * @param ring Local coordinates. @param extent Width and height.
 * @param stop Cancellation between vertex batches.
 * @return Ring without a repeated end point.
 */
Path clip(Path ring, double extent, std::stop_token stop) {
    for (unsigned axis : {0U, 1U}) {
        for (double edge : {0., extent}) {
            if (ring.empty())
                return {};
            Path result;
            auto inside = [&](Point p) { return edge == 0 ? p[axis] >= 0 : p[axis] <= edge; };
            Point last = ring.back();
            std::size_t visited = 0;
            for (Point p : ring) {
                if ((visited++ & 1023U) == 0 && stop.stop_requested())
                    return {};
                if (result.size() >= 2000000)
                    throw std::runtime_error("clipped ring limit");
                if (inside(last) != inside(p))
                    result.push_back(intersection(last, p, axis, edge));
                if (inside(p))
                    result.push_back(p);
                last = p;
            }
            result.erase(std::unique(result.begin(), result.end()), result.end());
            if (result.size() > 1 && result.front() == result.back())
                result.pop_back();
            ring = std::move(result);
        }
    }
    return ring;
}

/** @brief Determine winding in screen coordinates with positive Y south.
 * @param ring Unclosed path. @return Twice the signed area, positive for exteriors.
 */
double area(const Path& ring) {
    double sum = 0;
    Point previous = ring.back();
    for (Point p : ring) {
        sum += previous[0] * p[1] - previous[1] * p[0];
        previous = p;
    }
    return sum;
}

/** @brief Clip each segment independently and split disconnected runs.
 * @param line Source vertices. @param extent Tile width.
 * @param stop Cancellation between segment batches. @param emit Consume visible runs.
 */
void lines(const Path& line, double extent, std::stop_token stop, auto emit) {
    Path run;
    for (std::size_t i = 1; i < line.size(); ++i) {
        if ((i & 1023U) == 0 && stop.stop_requested())
            return;
        Point a = line[i - 1], b = line[i];
        bool visible = true;
        for (unsigned axis : {0U, 1U}) {
            for (double edge : {0., extent}) {
                auto outside = [&](Point p) { return edge == 0 ? p[axis] < 0 : p[axis] > edge; };
                if (outside(a) && outside(b)) {
                    visible = false;
                    break;
                }
                if (outside(a))
                    a = intersection(a, b, axis, edge);
                else if (outside(b))
                    b = intersection(a, b, axis, edge);
            }
            if (!visible)
                break;
        }
        if (!visible || a == b)
            continue;
        if (!run.empty() && run.back() != a) {
            emit(run);
            run.clear();
        }
        if (run.empty())
            run.push_back(a);
        run.push_back(b);
    }
    if (!run.empty())
        emit(run);
}
} // namespace

void geometry(const std::vector<std::uint32_t>& words, unsigned type, unsigned extent, TileKey key,
              const GeographicFeature* source, FeatureTile& tile, Budget& budget,
              VectorTiming& timing) {
    const auto start = Clock::now();
    double conversion_s = 0;
    const double width = std::ldexp(1., static_cast<int>(key.level));
    auto emit = [&](const Path& path, bool hole = false) {
        if (!source)
            return;
        if (!budget.parts)
            throw std::runtime_error("fragment limit");
        --budget.parts;
        if (!hole) {
            std::size_t charge = 512 + source->id.size() + source->name.size();
            for (const auto& [k, v] : source->attributes)
                charge += 128 + k.size() + v.size();
            if (charge > budget.metadata)
                throw std::runtime_error("fragment metadata limit");
            budget.metadata -= charge;
            const auto index = tile.content.size();
            tile.content.push_back(*source);
            tile.content.back().id += "/" + std::to_string(index);
        }
        auto& output = tile.content.back().paths.emplace_back();
        output.reserve(path.size() + 1);
        const auto before = Clock::now();
        for (auto [x, y] : path) {
            if ((output.size() & 1023U) == 0 && budget.stop.stop_requested())
                return;
            const double u = (key.x + x / extent) / width;
            const double v = (key.y + y / extent) / width;
            const auto point = mathforge::inverse_normalized_mercator({u, v});
            output.push_back({point.longitude_rad, point.latitude_rad});
        }
        if (type == 3)
            output.push_back(output.front());
        conversion_s += std::chrono::duration<double>(Clock::now() - before).count();
    };
    std::size_t cursor = 0;
    auto take = [&] {
        if (cursor == words.size())
            throw std::runtime_error("truncated geometry");
        return words[cursor++];
    };
    std::array<std::int64_t, 2> position{};
    auto point = [&]() -> Point {
        for (auto& component : position) {
            const auto value = take();
            component += static_cast<std::int64_t>(value >> 1) ^ -std::int64_t(value & 1U);
            if (std::abs(component) > 16777216)
                throw std::runtime_error("coordinate limit");
        }
        return {static_cast<double>(position[0]), static_cast<double>(position[1])};
    };
    bool exterior = false, visible = false;
    do {
        if (budget.stop.stop_requested())
            return;
        const auto move = take();
        const auto count = move >> 3;
        if ((move & 7U) != 1 || !count || (type != 1 && count != 1) || count > budget.parts)
            throw std::runtime_error("invalid MoveTo");
        budget.parts -= count;
        if (type == 1) {
            for (unsigned i = 0; i < count; ++i) {
                if ((i & 1023U) == 0 && budget.stop.stop_requested())
                    return;
                auto p = point();
                if (p[0] >= 0 && p[0] <= extent && p[1] >= 0 && p[1] <= extent)
                    emit(Path{p});
            }
            if (cursor != words.size())
                throw std::runtime_error("unexpected point command");
            break;
        }
        Path path{point()};
        const auto line = take();
        if ((line & 7U) != 2 || (line >> 3) < type - 1 || (line >> 3) > (words.size() - cursor) / 2)
            throw std::runtime_error("invalid LineTo");
        for (unsigned i = 0; i < (line >> 3); ++i) {
            if ((i & 1023U) == 0 && budget.stop.stop_requested())
                return;
            auto p = point();
            if (p == path.back())
                throw std::runtime_error("zero LineTo delta");
            path.push_back(p);
        }
        if (type == 2) {
            if (source)
                lines(path, extent, budget.stop, emit);
            continue;
        }
        if (take() != 15 || path.front() == path.back())
            throw std::runtime_error("invalid ClosePath");
        const double winding = area(path);
        const bool hole = winding < 0;
        if (!winding || (hole && !exterior))
            throw std::runtime_error("invalid polygon winding");
        exterior = true;
        if (!source)
            continue;
        path = clip(std::move(path), extent, budget.stop);
        const bool valid = path.size() >= 3 && area(path) != 0;
        if (!hole)
            visible = valid;
        if (visible && valid)
            emit(path, hole);
    } while (cursor < words.size());
    timing.convert_s += conversion_s;
    timing.geometry_s += std::chrono::duration<double>(Clock::now() - start).count() - conversion_s;
}
} // namespace earthforge::mvt
