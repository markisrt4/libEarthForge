#include "../failure.hpp"
#include "earthforge/layers/boundary_geometry_builder.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include <limits>
#include <stdexcept>
using namespace earthforge;
static_assert(boundary_style(BoundaryKind::country, false) ==
              BoundaryStyle{0xf1f5f8, 0.62, 1.8, 18, 0x0fff});
static_assert(boundary_style(BoundaryKind::disputed, false) ==
              BoundaryStyle{0xffca72, 0.7, 1.6, 12, 0x00ff});
static_assert(boundary_style(BoundaryKind::state, false) ==
              BoundaryStyle{0xe7eff6, 0.45, 1.25, 12, 0x000f});
static_assert(boundary_style(BoundaryKind::state, true) ==
              BoundaryStyle{0x59d8ff, 0.9, 2.5, 12, 0x000f});
static_assert(boundary_style(BoundaryKind::country, true).dash_pattern == 0x0fff);
static_assert(boundary_style(BoundaryKind::country, false).visible_px() == 13.5);
static_assert(boundary_style(BoundaryKind::state, true).visible_px() == 3);
static_assert(boundary_style(BoundaryKind::disputed, false).visible_px() == 6);
int main() {
    const GeographicPoint a{0, 0}, b{0.1, 0}, c{0.1, 0.1}, d{0, 0.1}, e{0.2, 0}, f{0.2, 0.1};
    const BoundaryRings left{{a, b, c, d, a}}, right{{b, e, f, c, b}};
    const auto shared = build_boundary_paths({left, right}, BoundaryEdges::shared);
    if (shared != std::vector<Polyline>{{b, c}})
        return earthforge::test_failure(1);
    if (!build_boundary_paths({left, left}, BoundaryEdges::shared).size())
        return earthforge::test_failure(2);
    if (!build_boundary_paths({BoundaryRings{left.front(), left.front()}}, BoundaryEdges::shared)
             .empty())
        return earthforge::test_failure(3);
    const auto cycle = build_boundary_paths({left}, BoundaryEdges::all);
    if (cycle.size() != 1 || cycle.front().size() != 5 ||
        cycle.front().front() != cycle.front().back())
        return earthforge::test_failure(4);
    BoundaryLayer layer;
    layer.replace({{{"state", BoundaryKind::state, false, shared}}, "fixture"});
    try {
        layer.replace({{{"bad",
                         BoundaryKind::state,
                         false,
                         {{a, {0, std::numeric_limits<double>::infinity()}}}}},
                       "fixture"});
        return earthforge::test_failure(5);
    } catch (const std::invalid_argument&) {
    }
    if (layer.snapshot().regions.front().name != "state")
        return earthforge::test_failure(6);
    try {
        build_boundary_paths({BoundaryRings{{a, b, c, d}}}, BoundaryEdges::all);
        return earthforge::test_failure(7);
    } catch (const std::invalid_argument&) {
    }
    const auto retained = layer.shared_snapshot();
    const auto copy = layer;
    if (!retained || copy.shared_snapshot() != retained)
        return earthforge::test_failure(8);
    layer.replace({{{"replacement", BoundaryKind::country, false, shared}}, "fixture"});
    if (layer.shared_snapshot() == retained || retained->regions.front().name != "state" ||
        copy.snapshot().regions.front().name != "state")
        return earthforge::test_failure(9);
    const BoundaryLayer empty;
    if (empty.shared_snapshot() || !empty.snapshot().regions.empty())
        return earthforge::test_failure(10);
    return 0;
}
