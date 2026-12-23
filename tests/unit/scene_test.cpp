#include "../failure.hpp"
#include "earthforge/camera/camera_controls.hpp"
#include "earthforge/scene/scene.hpp"
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace earthforge;
namespace {
/** @brief Simulated camera with a controllable refusal. */
struct TestCamera final : CameraIf {
    MapCamera pose{{}, 8, 0, 0}; ///< Last accepted camera pose.
    bool reject = false;         ///< Simulated backend rejection.
    MapCamera view() const override { return pose; }
    bool apply_view(const MapCamera& value) override {
        if (reject)
            return false;
        pose = value;
        return true;
    }
};
/** @brief Synthetic provider supporting invalid replacement attempts. */
struct Fixture final : BoundaryProviderIf {
    std::string credit = "Synthetic attribution"; ///< Test attribution.
    BoundarySnapshot load() override {
        return {{{"Line", BoundaryKind::state, false, {{{3, 0}, {-3, 0}}}}}, credit};
    }
};
} // namespace
int main() {
    Scene scene;
    Fixture fixture;
    scene.load_boundaries(fixture);
    fixture.credit.clear();
    try {
        scene.load_boundaries(fixture);
        return earthforge::test_failure(1);
    } catch (const std::invalid_argument&) {
    }
    if (scene.boundaries().snapshot().attribution != "Synthetic attribution")
        return earthforge::test_failure(2);
    auto project = [](GeographicPoint point, double) -> std::optional<ScreenPoint> {
        return ScreenPoint{100 * point.longitude_rad, 100 * point.latitude_rad};
    };
    if (scene.pick({0, 0}, project) || !scene.pick({310, 0}, project) ||
        !scene.pick({-310, 0}, project))
        return earthforge::test_failure(13);
    scene.clear_boundaries();
    if (!scene.boundaries().snapshot().regions.empty() ||
        !scene.boundaries().snapshot().attribution.empty())
        return earthforge::test_failure(3);

    constexpr double pi = std::numbers::pi;
    TestCamera camera;
    CameraControls controls(camera,
                            {nullptr,
                             [](GeographicPoint, double bearing, double range) {
                                 if (std::abs(bearing - std::numbers::pi / 2) > 1e-12 ||
                                     range != 25)
                                     throw std::logic_error("Wrong screen-relative pan");
                                 return GeographicPoint{0.5, 0.5};
                             }},
                            pi / 3);
    Entity target;
    target.id = "station";
    target.position = {0.1, 0.2};
    scene.entities().update({&target, 1});
    controls.track_entity(target.id);
    if (!controls.advance_entities(scene.entities()) || camera.pose.center != target.position)
        return test_failure(13);
    scene.entities().remove(target.id);
    if (!controls.advance_entities(scene.entities()) || camera.pose.center != target.position)
        return test_failure(14);
    OverlaySnapshot state;
    state.vehicle = VehicleFrame{{0.2, 0.1}, {}};
    Aircraft plane{};
    plane.icao = "ABC123";
    plane.position = {1, 0};
    state.aircraft.push_back(plane);
    controls.track_aircraft(plane.icao);
    controls.camera_update(true);
    if (!controls.advance(state) || camera.pose.center != plane.position)
        return earthforge::test_failure(4);
    if (!controls.orbit(pi / 2) || !controls.tilt(pi) || camera.pose.pitch_rad != pi / 3 ||
        camera.pose.center != plane.position || camera.pose.zoom_level != 8)
        return earthforge::test_failure(5);
    state.aircraft.clear();
    if (!controls.advance(state) || camera.pose.center != plane.position)
        return earthforge::test_failure(6);
    camera.reject = true;
    if (controls.pan(0, 25))
        return earthforge::test_failure(7);
    camera.reject = false;
    plane.position = {-1, 0};
    state.aircraft.push_back(plane);
    if (!controls.advance(state) || camera.pose.center != plane.position)
        return earthforge::test_failure(8);
    if (!controls.pan(0, 25))
        return earthforge::test_failure(9);
    controls.camera_update(true);
    if (!controls.advance(state) || camera.pose.center != GeographicPoint{0.5, 0.5})
        return earthforge::test_failure(10);
    controls.follow_vehicle();
    if (!controls.advance(state) || camera.pose.center != state.vehicle->position)
        return earthforge::test_failure(11);
    try {
        controls.tilt(std::numeric_limits<double>::infinity());
        return earthforge::test_failure(12);
    } catch (const std::invalid_argument&) {
    }
}
