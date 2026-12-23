#include "earthforge/camera/camera_controls.hpp"
#include "earthforge/scene/scene.hpp"
#include <cmath>
#include <gtest/gtest.h>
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
TEST(Scene, ControlsAndBoundaries) {
    Scene scene;
    Fixture fixture;
    scene.load_boundaries(fixture);
    fixture.credit.clear();
    ASSERT_THROW(scene.load_boundaries(fixture), std::invalid_argument) << "case 1";
    ASSERT_FALSE((scene.boundaries().snapshot().attribution != "Synthetic attribution"))
        << "case 2";
    auto project = [](GeographicPoint point, double) -> std::optional<ScreenPoint> {
        return ScreenPoint{100 * point.longitude_rad, 100 * point.latitude_rad};
    };
    ASSERT_FALSE((scene.pick({0, 0}, project) || !scene.pick({310, 0}, project) ||
                  !scene.pick({-310, 0}, project)))
        << "case 13";
    scene.clear_boundaries();
    ASSERT_FALSE((!scene.boundaries().snapshot().regions.empty() ||
                  !scene.boundaries().snapshot().attribution.empty()))
        << "case 3";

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
    ASSERT_FALSE(
        (!controls.advance_entities(scene.entities()) || camera.pose.center != target.position))
        << "case 13";
    scene.entities().remove(target.id);
    ASSERT_FALSE(
        (!controls.advance_entities(scene.entities()) || camera.pose.center != target.position))
        << "case 14";
    OverlaySnapshot state;
    state.vehicle = VehicleFrame{{0.2, 0.1}, {}};
    Aircraft plane{};
    plane.icao = "ABC123";
    plane.position = {1, 0};
    state.aircraft.push_back(plane);
    controls.track_aircraft(plane.icao);
    controls.camera_update(true);
    ASSERT_FALSE((!controls.advance(state) || camera.pose.center != plane.position)) << "case 4";
    ASSERT_FALSE((!controls.orbit(pi / 2) || !controls.tilt(pi) ||
                  camera.pose.pitch_rad != pi / 3 || camera.pose.center != plane.position ||
                  camera.pose.zoom_level != 8))
        << "case 5";
    state.aircraft.clear();
    ASSERT_FALSE((!controls.advance(state) || camera.pose.center != plane.position)) << "case 6";
    camera.reject = true;
    ASSERT_FALSE((controls.pan(0, 25))) << "case 7";
    camera.reject = false;
    plane.position = {-1, 0};
    state.aircraft.push_back(plane);
    ASSERT_FALSE((!controls.advance(state) || camera.pose.center != plane.position)) << "case 8";
    ASSERT_TRUE(controls.pan(0, 25)) << "case 9";
    controls.camera_update(true);
    ASSERT_FALSE((!controls.advance(state) || camera.pose.center != GeographicPoint{0.5, 0.5}))
        << "case 10";
    controls.follow_vehicle();
    ASSERT_FALSE((!controls.advance(state) || camera.pose.center != state.vehicle->position))
        << "case 11";
    ASSERT_THROW(controls.tilt(std::numeric_limits<double>::infinity()), std::invalid_argument)
        << "case 12";
}
