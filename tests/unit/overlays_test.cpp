#include "../failure.hpp"
#include "earthforge/datasets/catalog.hpp"
#include "earthforge/scene/overlay_primitives.hpp"
#include "earthforge/scene/overlays.hpp"
#include <limits>
#include <stdexcept>
using namespace earthforge;
int main() {
    Overlays layer;
    OverlaySnapshot scene;
    scene.route.points = {{0, 0}, {1, 1}};
    scene.route.complete = true;
    scene.route.maneuver = GeographicPoint{};
    scene.pois.push_back({"A", "Station", "fuel", {}});
    scene.aircraft.push_back({"abc", "Flight", {}});
    layer.replace(scene);
    if (layer.snapshot().route.maneuver || !layer.hover("A") || layer.hover("B"))
        return earthforge::test_failure(1);
    if (aircraft_scale(scene.aircraft.front()) != 0.583333 || poi_color("fuel") != 0xf15a16)
        return earthforge::test_failure(2);
    layer.hover("A");
    const auto primitives = overlay_primitives(layer);
    if (primitives.size() != 4 || primitives[0].size_px != 9 || primitives[1].rgb != 0x35bfff ||
        primitives[2].size_px != 25 || primitives[3].vertices.size() != 1)
        return earthforge::test_failure(8);
    scene.aircraft.front().heading_rad = std::numeric_limits<double>::infinity();
    try {
        layer.replace(scene);
        return earthforge::test_failure(3);
    } catch (const std::invalid_argument&) {
    }
    if (layer.hovered() != "A")
        return earthforge::test_failure(4);
    layer.replace({});
    if (!layer.hovered().empty())
        return earthforge::test_failure(5);
    const std::filesystem::path file = __FILE__;
    Catalog catalog(file.parent_path(), {{"b", "fixture", DatasetKind::style, file.filename()},
                                         {"a", "fixture", DatasetKind::style, file.filename()}});
    if (catalog.preferred(DatasetKind::terrain) ||
        catalog.preferred(DatasetKind::style) != &catalog.at("a"))
        return earthforge::test_failure(6);
    try {
        Catalog rejected(file.parent_path(),
                         {{"escape", "fixture", DatasetKind::style, "../../CMakeLists.txt"}});
        return earthforge::test_failure(7);
    } catch (const std::invalid_argument&) {
    }
}
