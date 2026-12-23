#include "earthforge/datasets/catalog.hpp"
#include "earthforge/scene/overlay_primitives.hpp"
#include "earthforge/scene/overlays.hpp"
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
using namespace earthforge;
TEST(Overlays, SnapshotAndCatalog) {
    Overlays layer;
    OverlaySnapshot scene;
    scene.route.points = {{0, 0}, {1, 1}};
    scene.route.complete = true;
    scene.route.maneuver = GeographicPoint{};
    scene.pois.push_back({"A", "Station", "fuel", {}});
    scene.aircraft.push_back({"abc", "Flight", {}});
    layer.replace(scene);
    ASSERT_FALSE((layer.snapshot().route.maneuver || !layer.hover("A") || layer.hover("B")))
        << "case 1";
    ASSERT_FALSE(
        (aircraft_scale(scene.aircraft.front()) != 0.583333 || poi_color("fuel") != 0xf15a16))
        << "case 2";
    layer.hover("A");
    const auto primitives = overlay_primitives(layer);
    ASSERT_FALSE((primitives.size() != 4 || primitives[0].size_px != 9 ||
                  primitives[1].rgb != 0x35bfff || primitives[2].size_px != 25 ||
                  primitives[3].vertices.size() != 1))
        << "case 8";
    scene.aircraft.front().heading_rad = std::numeric_limits<double>::infinity();
    ASSERT_THROW(layer.replace(scene), std::invalid_argument) << "case 3";
    ASSERT_FALSE((layer.hovered() != "A")) << "case 4";
    layer.replace({});
    ASSERT_FALSE((!layer.hovered().empty())) << "case 5";
    const std::filesystem::path file = __FILE__;
    Catalog catalog(file.parent_path(), {{"b", "fixture", DatasetKind::style, file.filename()},
                                         {"a", "fixture", DatasetKind::style, file.filename()}});
    ASSERT_FALSE((catalog.preferred(DatasetKind::terrain) ||
                  catalog.preferred(DatasetKind::style) != &catalog.at("a")))
        << "case 6";
    try {
        Catalog rejected(file.parent_path(),
                         {{"escape", "fixture", DatasetKind::style, "../../CMakeLists.txt"}});
        FAIL() << "case 7";
    } catch (const std::invalid_argument&) {
    }
}
