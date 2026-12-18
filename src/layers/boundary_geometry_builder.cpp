// Adapted from OpenRoadCode apps/launchers/state_boundary_overlay.py (MIT).
#include "earthforge/layers/boundary_geometry_builder.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
namespace earthforge {
namespace {
using Edge = std::pair<GeographicPoint, GeographicPoint>;
Edge edge(GeographicPoint a, GeographicPoint b) { return a < b ? Edge{a, b} : Edge{b, a}; }
} // namespace
std::vector<Polyline> build_boundary_paths(const std::vector<BoundaryRings>& regions,
                                           BoundaryEdges selection) {
    std::map<Edge, std::size_t> counts;
    for (const auto& region : regions) {
        std::set<Edge> unique;
        for (const auto& ring : region) {
            if (ring.size() < 4 || !std::all_of(ring.begin(), ring.end(), valid_point) ||
                topology_point(ring.front()) != topology_point(ring.back())) {
                throw std::invalid_argument("Invalid boundary ring");
            }
            for (std::size_t i = 1; i < ring.size(); ++i) {
                const auto a = topology_point(ring[i - 1]), b = topology_point(ring[i]);
                if (a != b)
                    unique.insert(edge(a, b));
            }
        }
        for (const auto& e : unique)
            ++counts[e];
    }
    std::set<Edge> remaining;
    std::map<GeographicPoint, std::set<GeographicPoint>> neighbors;
    for (const auto& [e, count] : counts) {
        if (selection == BoundaryEdges::shared && count < 2)
            continue;
        remaining.insert(e);
        neighbors[e.first].insert(e.second);
        neighbors[e.second].insert(e.first);
    }
    std::vector<Polyline> paths;
    auto walk = [&](GeographicPoint start, GeographicPoint end) {
        Polyline path{start, end};
        remaining.erase(edge(start, end));
        while (neighbors.at(end).size() == 2) {
            const auto& adjacent = neighbors.at(end);
            auto next = std::find_if(adjacent.begin(), adjacent.end(),
                                     [&](auto p) { return remaining.contains(edge(end, p)); });
            if (next == adjacent.end())
                break;
            remaining.erase(edge(end, *next));
            end = *next;
            path.push_back(end);
        }
        paths.push_back(std::move(path));
    };
    for (const auto& [start, adjacent] : neighbors) {
        if (adjacent.size() == 2)
            continue;
        for (auto end : adjacent)
            if (remaining.contains(edge(start, end)))
                walk(start, end);
    }
    while (!remaining.empty()) {
        const auto [start, end] = *remaining.begin();
        walk(start, end);
    }
    return paths;
}
} // namespace earthforge
