#include "earthforge/transport/orc_presentation.hpp"
#include <numbers>
using namespace earthforge;
namespace {
struct Camera final : CameraIf {
    MapCamera pose{};
    MapCamera view() const override { return pose; }
    bool apply_view(const MapCamera& value) override { pose = value; return true; }
};
}
int main() {
    Camera camera;
    OrcPresentation adapter({[](GeographicPoint, GeographicPoint) { return 0.0; },
                             [](GeographicPoint p, double, double) { return p; }});
    if (adapter.feedback(camera, 0)) return 1;
    if (!adapter.command(R"({"command":"set_camera","latitude":45,"longitude":-90,
        "zoom":10,"bearing":90,"pitch":0,"follow_position":true})", camera, 0)) return 2;
    if (camera.pose.center.longitude_rad != -std::numbers::pi/2 ||
        camera.pose.bearing_rad != std::numbers::pi/2 || !adapter.feedback(camera, 0)) return 3;
    if (!adapter.command(R"({"command":"set_position","latitude":0,"longitude":0})",
                         camera, 0.01)) return 4;
    if (!adapter.advance(camera, 0.01) || camera.pose.center != GeographicPoint{}) return 5;
    if (adapter.feedback(camera, 0.01) || !adapter.feedback(camera, 0.05) ||
        adapter.feedback(camera, 1)) return 6;
    adapter.gesture();
    camera.pose.center = {1,1};
    adapter.advance(camera, 2);
    if (camera.pose.center != GeographicPoint{1,1}) return 7;
    if (adapter.command(R"({"command":"set_center","latitude":91,"longitude":0})",
                        camera, 3) || adapter.command("{}", camera, 3)) return 8;
}
