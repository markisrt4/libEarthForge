// ORC component_test/vehicle_motion_cli.cpp, docs/OpenRoadCode-LICENSE.
#include "earthforge/graphics/vehicle_marker.hpp"
#include "earthforge/scene/overlay_primitives.hpp"
#include <gtest/gtest.h>
using namespace earthforge;
TEST(VehicleMarker, PixelsAndHeading) {
    const auto& pixels = vehicle_pixels();
    const auto pixel = [&](unsigned x, unsigned y, unsigned channel) {
        return pixels[(y * vehicle_icon_size_px + x) * 4 + channel];
    };
    ASSERT_FALSE((pixel(32, 20, 3) != 255 || pixel(32, 54, 3) || pixel(0, 0, 3))) << "case 1";
    ASSERT_FALSE((pixel(32, 20, 0) != 22 || pixel(32, 20, 1) != 139 || pixel(32, 20, 2) != 209))
        << "case 2";
    for (std::size_t i = 0; i < pixels.size(); i += 4)
        for (unsigned c = 0; c < 3; ++c)
            ASSERT_FALSE((pixels[i + c] > pixels[i + 3])) << "case 3";
    Overlays overlays;
    OverlaySnapshot scene;
    scene.vehicle = VehicleFrame{{}, 0.0};
    overlays.replace(scene);
    const auto arrow = overlay_primitives(overlays);
    ASSERT_FALSE((arrow.size() != 1 || arrow.front().vehicle_heading_rad != 0.0)) << "case 4";
    scene.vehicle->heading_rad.reset();
    overlays.replace(scene);
    const auto dot = overlay_primitives(overlays);
    ASSERT_FALSE((dot.size() != 2 || dot.back().vehicle_heading_rad || dot.back().size_px != 14))
        << "case 5";
}
