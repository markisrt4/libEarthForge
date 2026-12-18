#include "../failure.hpp"
#include "earthforge/transport/orc_presentation.hpp"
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
int main() {
    Camera camera;
    OrcPresentation adapter({[](GeographicPoint, GeographicPoint) { return 0.0; },
                             [](GeographicPoint p, double, double) { return p; }});
    if (adapter.feedback(camera, 0))
        return earthforge::test_failure(1);
    if (!adapter.command(R"({"command":"set_camera","latitude":45,"longitude":-90,
        "zoom":10,"bearing":90,"pitch":0,"follow_position":true})",
                         camera, 0))
        return earthforge::test_failure(2);
    if (camera.pose.center.longitude_rad != -std::numbers::pi / 2 ||
        camera.pose.bearing_rad != std::numbers::pi / 2 || !adapter.feedback(camera, 0))
        return earthforge::test_failure(3);
    if (!adapter.command(R"({"command":"set_position","latitude":0,"longitude":0})", camera, 0.01))
        return earthforge::test_failure(4);
    if (!adapter.advance(camera, 0.01) || camera.pose.center != GeographicPoint{})
        return earthforge::test_failure(5);
    if (adapter.feedback(camera, 0.01) || !adapter.feedback(camera, 0.05) ||
        adapter.feedback(camera, 1))
        return earthforge::test_failure(6);
    adapter.gesture();
    camera.pose.center = {1, 1};
    adapter.advance(camera, 2);
    if (camera.pose.center != GeographicPoint{1, 1})
        return earthforge::test_failure(7);
    if (adapter.command(R"({"command":"set_center","latitude":91,"longitude":0})", camera, 3) ||
        adapter.command("{}", camera, 3))
        return earthforge::test_failure(8);
    Overlays overlays;
    if (!apply_orc_overlay(R"({"command":"set_route","geojson":{"type":"Feature",
        "properties":{},"geometry":{"type":"LineString","coordinates":[[0,0],[90,45]]}}})",
                           overlays))
        return earthforge::test_failure(9);
    if (!apply_orc_overlay(R"({"command":"set_poi_results","geojson":{"type":"FeatureCollection",
        "features":[{"type":"Feature","properties":{"id":"fuel1","category":"fuel"},
        "geometry":{"type":"Point","coordinates":[1,1]}}]}})",
                           overlays) ||
        !overlays.hover("fuel1"))
        return earthforge::test_failure(10);
    if (!apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"FeatureCollection",
        "features":[{"type":"Feature","properties":{"icao":"ABC123","altitude_ft":5000,
        "heading_deg":90},"geometry":{"type":"Point","coordinates":[90,45]}}]}})",
                           overlays))
        return earthforge::test_failure(11);
    const auto& plane = overlays.snapshot().aircraft.at(0);
    if (overlays.hovered() != "fuel1" ||
        plane.position != overlays.snapshot().route.points.back() ||
        plane.altitude->altitude_m != 1524 || plane.heading_rad != std::numbers::pi / 2)
        return earthforge::test_failure(12);
    if (apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"Point"}})", overlays) ||
        overlays.snapshot().aircraft.size() != 1)
        return earthforge::test_failure(13);
    if (!apply_orc_overlay(R"({"command":"set_route","geojson":{"type":"FeatureCollection",
        "features":[]}})",
                           overlays) ||
        !overlays.snapshot().route.points.empty() || overlays.snapshot().aircraft.size() != 1)
        return earthforge::test_failure(14);
    if (!apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"Feature",
        "properties":{"icao":"ABC123","altitude_m":1200,"altitude_reference":"ellipsoid",
        "heading_rad":1,"pitch_deg":45,"roll_deg":-90,"course_rad":0.2},
        "geometry":{"type":"Point","coordinates":[1,2]}}})",
                           overlays))
        return earthforge::test_failure(15);
    const auto& track = overlays.snapshot().aircraft.at(0);
    if (track.altitude->reference != AltitudeReference::ellipsoid ||
        track.pitch_rad != std::numbers::pi / 4 || track.roll_rad != -std::numbers::pi / 2 ||
        track.course_rad != 0.2)
        return earthforge::test_failure(16);
    if (apply_orc_overlay(R"({"command":"set_aircraft","geojson":{"type":"Feature",
        "properties":{"icao":"ABC123","heading_rad":1,"heading_deg":90},
        "geometry":{"type":"Point","coordinates":[1,2]}}})",
                          overlays))
        return earthforge::test_failure(17);
}
