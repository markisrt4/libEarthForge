#include "earthforge/camera/flight_camera.hpp"
#include "earthforge/datasets/tile.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include "earthforge/interfaces/building_provider_if.hpp"
#include "earthforge/interfaces/imagery_provider_if.hpp"
#include "earthforge/interfaces/terrain_provider_if.hpp"
#include "earthforge/scene/scene.hpp"
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <type_traits>

using namespace earthforge;
namespace {
/** @brief Pose recorder for capability and validation tests. */
class FlightCamera final : public CameraIf {
  public:
    CameraLimits limits() const noexcept override { return {.flight = available}; }
    MapCamera view() const override { return {}; }
    std::optional<FlightView> flight_view() const override { return pose; }
    bool available = false; ///< Simulate a surface-only backend.
  private:
    std::optional<FlightView> pose;
    bool apply_flight(const FlightView& value) override {
        pose = value;
        return true;
    }
    bool apply_view(const MapCamera&) override {
        pose.reset();
        return true;
    }
};
FlightView record(const Aircraft& plane, FlightMode, double) {
    return {plane.position, plane.altitude->altitude_m, *plane.heading_rad, *plane.pitch_rad,
            *plane.roll_rad};
}
} // namespace
static_assert(std::is_abstract_v<TerrainProviderIf> && std::is_abstract_v<ImageryProviderIf> &&
              std::is_abstract_v<BuildingProviderIf>);
TEST(FlightScene, FlightCapabilitiesAndOverlays) {
    constexpr double pi = std::numbers::pi;
    GeographicExtent extent{{3, -1}, {-3, 1}};
    ASSERT_FALSE(
        (!extent.contains({pi, 0}) || !extent.contains({-pi, 0}) || extent.contains({0, 0})))
        << "case 1";
    auto pieces = split_antimeridian(Polyline{{3, 0}, {-3, 1}});
    ASSERT_FALSE((pieces.size() != 2 || pieces[0].back().longitude_rad != pi ||
                  pieces[1].front().longitude_rad != -pi ||
                  std::abs(pieces[0].back().latitude_rad - 0.5) > 1e-12))
        << "case 2";
    ASSERT_FALSE((split_antimeridian(Polyline{{-pi, 0}, {pi, 0}, {3, 1}}).size() != 1)) << "case 3";
    Scene scene;
    auto& overlays = scene.overlays();
    Aircraft plane{};
    plane.icao = "ABC123";
    plane.heading_rad = 0.4;
    plane.pitch_rad = 0.1;
    plane.roll_rad = -0.3;
    plane.altitude = AircraftAltitude{1200, AltitudeReference::pressure};
    overlays.update_track(plane);
    FlightCamera camera;
    const auto track = [&] {
        return track_flight(camera, overlays.snapshot(), plane.icao, FlightMode::cockpit, 0,
                            record);
    };
    ASSERT_FALSE((track() != FlightResult::unsupported)) << "case 4";
    camera.available = true;
    ASSERT_FALSE((track() != FlightResult::wrong_datum)) << "case 5";
    plane.altitude->reference = AltitudeReference::ellipsoid;
    plane.position = {0.01, 0};
    overlays.update_track(plane, 2);
    plane.position = {0.02, 0};
    overlays.update_track(plane, 2);
    ASSERT_FALSE((track() != FlightResult::applied || camera.flight_view()->roll_rad != -0.3 ||
                  overlays.snapshot().aircraft.front().trail.size() != 2))
        << "case 6";
    ASSERT_FALSE(
        (camera.set_flight_view({{}, 0, 0, pi, 0}) || camera.flight_view()->altitude_m != 1200))
        << "case 7";
    ASSERT_FALSE((!camera.set_view({}) || camera.flight_view())) << "case 8";
    auto projection = [](GeographicPoint p, double) -> std::optional<ScreenPoint> {
        return ScreenPoint{p.longitude_rad * 1000, p.latitude_rad * 1000};
    };
    overlays.update_pois({{"station", "Station", "fuel", plane.position}});
    auto hit = scene.hover({20, 0}, projection);
    ASSERT_FALSE((!hit || hit->layer != Layer::aircraft || hit->id != "ABC123")) << "case 9";
    scene.layout().reorder(
        {Layer::boundaries, Layer::route, Layer::aircraft, Layer::vehicle, Layer::pois});
    hit = scene.hover({20, 0}, projection);
    ASSERT_FALSE((!hit || overlays.hovered() != "station")) << "case 10";
    scene.layout().show(Layer::pois, false);
    scene.layout().show(Layer::aircraft, false);
    ASSERT_FALSE((scene.hover({20, 0}, projection) || !overlays.hovered().empty())) << "case 11";
    ASSERT_THROW(scene.layout().reorder({}), std::invalid_argument) << "case 12";
    Route route;
    route.points = {{3, 0}, {-3, 0}};
    overlays.update_route(route);
    ASSERT_FALSE((scene.pick({0, 0}, projection))) << "case 13";
    plane.roll_rad = std::numeric_limits<double>::infinity();
    ASSERT_THROW(overlays.update_track(plane), std::invalid_argument) << "case 14";
    ASSERT_FALSE((overlays.snapshot().aircraft.front().roll_rad != -0.3)) << "case 15";
}
