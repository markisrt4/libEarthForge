#include "earthforge/transport/orc_presentation.hpp"
#include <gtest/gtest.h>
#include <numbers>
using namespace earthforge;
namespace {
/** @brief In-memory camera for legacy payload round trips. */
struct Camera final : CameraIf {
    MapCamera pose{}; ///< Last accepted camera pose.
    MapCamera view() const override { return pose; }
    bool apply_view(const MapCamera& value) override {
        pose = value;
        return true;
    }
};
} // namespace
TEST(OrcPresentation, AdaptsPresentation) {
    Camera camera;
    OrcPresentation adapter({[](GeographicPoint, GeographicPoint) { return 0.0; },
                             [](GeographicPoint p, double, double) { return p; }});
    ASSERT_FALSE((adapter.feedback(camera, 0))) << "case 1";
    ASSERT_FALSE((!adapter.command(R"({"command":"set_camera","latitude":45,"longitude":-90,
        "zoom":10,"bearing":90,"pitch":0,"follow_position":true})",
                                   camera, 0)))
        << "case 2";
    ASSERT_FALSE((camera.pose.center.longitude_rad != -std::numbers::pi / 2 ||
                  camera.pose.bearing_rad != std::numbers::pi / 2 || !adapter.feedback(camera, 0)))
        << "case 3";
    ASSERT_FALSE((
        !adapter.command(R"({"command":"set_position","latitude":0,"longitude":0})", camera, 0.01)))
        << "case 4";
    ASSERT_FALSE((!adapter.advance(camera, 0.01) || camera.pose.center != GeographicPoint{}))
        << "case 5";
    ASSERT_FALSE((adapter.feedback(camera, 0.01) || !adapter.feedback(camera, 0.05) ||
                  adapter.feedback(camera, 1)))
        << "case 6";
    adapter.gesture();
    camera.pose.center = {1, 1};
    adapter.advance(camera, 2);
    ASSERT_FALSE((camera.pose.center != GeographicPoint{1, 1})) << "case 7";
    ASSERT_FALSE(
        (adapter.command(R"({"command":"set_center","latitude":91,"longitude":0})", camera, 3) ||
         adapter.command("{}", camera, 3)))
        << "case 8";
    Overlays overlays;
    ASSERT_FALSE((!apply_orc_overlay(R"({"command":"set_route","geojson":{"type":"Feature",
        "properties":{},"geometry":{"type":"LineString","coordinates":[[0,0],[90,45]]}}})",
                                     overlays)))
        << "case 9";
    ASSERT_FALSE(
        (!apply_orc_overlay(R"({"command":"set_poi_results","geojson":{"type":"FeatureCollection",
        "features":[{"type":"Feature","properties":{"id":"fuel1","category":"fuel"},
        "geometry":{"type":"Point","coordinates":[1,1]}}]}})",
                            overlays) ||
         !overlays.hover("fuel1")))
        << "case 10";
    ASSERT_FALSE(
        (!apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"FeatureCollection",
        "features":[{"type":"Feature","properties":{"icao":"ABC123","altitude_ft":5000,
        "heading_deg":90},"geometry":{"type":"Point","coordinates":[90,45]}}]}})",
                            overlays)))
        << "case 11";
    const auto& plane = overlays.snapshot().aircraft.at(0);
    ASSERT_FALSE((overlays.hovered() != "fuel1" ||
                  plane.position != overlays.snapshot().route.points.back() ||
                  plane.altitude->altitude_m != 1524 || plane.heading_rad != std::numbers::pi / 2))
        << "case 12";
    ASSERT_FALSE(
        (apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"Point"}})", overlays) ||
         overlays.snapshot().aircraft.size() != 1))
        << "case 13";
    ASSERT_FALSE(
        (!apply_orc_overlay(R"({"command":"set_route","geojson":{"type":"FeatureCollection",
        "features":[]}})",
                            overlays) ||
         !overlays.snapshot().route.points.empty() || overlays.snapshot().aircraft.size() != 1))
        << "case 14";
    ASSERT_FALSE((!apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"Feature",
        "properties":{"icao":"ABC123","altitude_m":1200,"altitude_reference":"ellipsoid",
        "heading_rad":1,"pitch_deg":45,"roll_deg":-90,"course_rad":0.2},
        "geometry":{"type":"Point","coordinates":[1,2]}}})",
                                     overlays)))
        << "case 15";
    const auto& track = overlays.snapshot().aircraft.at(0);
    ASSERT_FALSE((track.altitude->reference != AltitudeReference::ellipsoid ||
                  track.pitch_rad != std::numbers::pi / 4 ||
                  track.roll_rad != -std::numbers::pi / 2 || track.course_rad != 0.2))
        << "case 16";
    ASSERT_FALSE((apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"Feature",
        "properties":{"icao":"ABC123","heading_rad":1,"heading_deg":90},
        "geometry":{"type":"Point","coordinates":[1,2]}}})",
                                    overlays)))
        << "case 17";
}
