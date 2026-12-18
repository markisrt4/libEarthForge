#include "../failure.hpp"
#include "earthforge/camera/flight_camera.hpp"
#include "earthforge/datasets/tile.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include "earthforge/interfaces/building_provider_if.hpp"
#include "earthforge/interfaces/imagery_provider_if.hpp"
#include "earthforge/interfaces/terrain_provider_if.hpp"
#include "earthforge/scene/scene.hpp"
#include <cmath>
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
int main() {
    constexpr double pi = std::numbers::pi;
    GeographicExtent extent{{3, -1}, {-3, 1}};
    if (!extent.contains({pi, 0}) || !extent.contains({-pi, 0}) || extent.contains({0, 0}))
        return earthforge::test_failure(1);
    auto pieces = split_antimeridian(Polyline{{3, 0}, {-3, 1}});
    if (pieces.size() != 2 || pieces[0].back().longitude_rad != pi ||
        pieces[1].front().longitude_rad != -pi ||
        std::abs(pieces[0].back().latitude_rad - 0.5) > 1e-12)
        return earthforge::test_failure(2);
    if (split_antimeridian(Polyline{{-pi, 0}, {pi, 0}, {3, 1}}).size() != 1)
        return earthforge::test_failure(3);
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
    if (track() != FlightResult::unsupported)
        return earthforge::test_failure(4);
    camera.available = true;
    if (track() != FlightResult::wrong_datum)
        return earthforge::test_failure(5);
    plane.altitude->reference = AltitudeReference::ellipsoid;
    plane.position = {0.01, 0};
    overlays.update_track(plane, 2);
    plane.position = {0.02, 0};
    overlays.update_track(plane, 2);
    if (track() != FlightResult::applied || camera.flight_view()->roll_rad != -0.3 ||
        overlays.snapshot().aircraft.front().trail.size() != 2)
        return earthforge::test_failure(6);
    if (camera.set_flight_view({{}, 0, 0, pi, 0}) || camera.flight_view()->altitude_m != 1200)
        return earthforge::test_failure(7);
    if (!camera.set_view({}) || camera.flight_view())
        return earthforge::test_failure(8);
    auto projection = [](GeographicPoint p, double) -> std::optional<ScreenPoint> {
        return ScreenPoint{p.longitude_rad * 1000, p.latitude_rad * 1000};
    };
    overlays.update_pois({{"station", "Station", "fuel", plane.position}});
    auto hit = scene.hover({20, 0}, projection);
    if (!hit || hit->layer != Layer::aircraft || hit->id != "ABC123")
        return earthforge::test_failure(9);
    scene.layout().reorder(
        {Layer::boundaries, Layer::route, Layer::aircraft, Layer::vehicle, Layer::pois});
    hit = scene.hover({20, 0}, projection);
    if (!hit || overlays.hovered() != "station")
        return earthforge::test_failure(10);
    scene.layout().show(Layer::pois, false);
    scene.layout().show(Layer::aircraft, false);
    if (scene.hover({20, 0}, projection) || !overlays.hovered().empty())
        return earthforge::test_failure(11);
    try {
        scene.layout().reorder({});
        return earthforge::test_failure(12);
    } catch (const std::invalid_argument&) {
    }
    Route route;
    route.points = {{3, 0}, {-3, 0}};
    overlays.update_route(route);
    if (scene.pick({0, 0}, projection))
        return earthforge::test_failure(13);
    plane.roll_rad = std::numeric_limits<double>::infinity();
    try {
        overlays.update_track(plane);
        return earthforge::test_failure(14);
    } catch (const std::invalid_argument&) {
    }
    if (overlays.snapshot().aircraft.front().roll_rad != -0.3)
        return earthforge::test_failure(15);
}
