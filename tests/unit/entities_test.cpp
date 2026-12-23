#include "earthforge/scene/entity_adapters.hpp"
#include "earthforge/scene/scene.hpp"
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace earthforge;
namespace {
bool rejects(auto operation) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}
} // namespace
TEST(Entities, RegistrationAndProjection) {
    Scene scene;
    auto& inventory = scene.entities();
    inventory.register_icon("pin", {1, 1, {16, 32, 64, 128}});
    ASSERT_FALSE((!rejects([&] { inventory.register_icon("pin", {1, 1, {0, 0, 0, 0}}); }) ||
                  !rejects([&] { inventory.register_icon("bad", {1, 1, {1, 0, 0, 0}}); }) ||
                  !rejects([&] { inventory.register_icon("short", {2, 2, {}}); })))
        << "case 1";
    Entity a = ground_entity({{3, 0}, 3}, "tracker", 1, 2);
    a.altitude = EntityAltitude{100, AltitudeReference::ellipsoid};
    a.history_limit = 2;
    a.icon = "pin";
    a.label = "Meter";
    a.layer = 2;
    Entity b = a;
    b.id = "sensor";
    b.layer = 1;
    b.update_hz = 1;
    inventory.update(std::array{a, b});
    ASSERT_FALSE(
        (inventory.due(a.id, 1.49) || !inventory.due(a.id, 1.5) || inventory.due(b.id, 1.5)))
        << "case 2";
    // Select the frontmost rendered identity, independent of product marker types.
    auto project = [](GeographicPoint, double height_m) -> std::optional<ScreenPoint> {
        return ScreenPoint{height_m, 0};
    };
    auto hit = scene.pick({100, 0}, project);
    ASSERT_FALSE((!hit || hit->id != a.id || hit->layer != Layer::entities ||
                  scene.pick({101, 0}, project) || !scene.pick({101, 0}, project, 0.5)))
        << "case 16";
    inventory.show_layer(a.layer, false);
    auto behind = scene.pick({100, 0}, project);
    ASSERT_FALSE((!behind || behind->id != b.id || hit->id != a.id)) << "case 17";
    inventory.show_layer(a.layer, true);
    auto bad = b;
    bad.icon = "missing";
    auto next = a;
    next.position = {-3, 1};
    next.timestamp_s = 3;
    next.heading_rad = -3;
    next.altitude->altitude_m = 200;
    ASSERT_FALSE((!rejects([&] { inventory.update(std::array{next, bad}); }) || !rejects([&] {
        inventory.update(std::array{next, next});
    }) || inventory.tracks().at(a.id).latest.timestamp_s != 1))
        << "case 3";
    bad = b;
    bad.position.latitude_rad = std::numeric_limits<double>::quiet_NaN();
    ASSERT_FALSE((!rejects([&] { inventory.update({&bad, 1}); }))) << "case 4";
    bad = b;
    bad.update_hz = 0;
    ASSERT_FALSE((!rejects([&] { inventory.update({&bad, 1}); }))) << "case 5";
    inventory.update({&next, 1});
    ASSERT_FALSE((!rejects([&] { inventory.update({&a, 1}); }))) << "case 6";
    inventory.sample(2);
    const auto& pose = inventory.tracks().at(a.id).display;
    ASSERT_FALSE((std::abs(std::abs(pose.position.longitude_rad) - std::numbers::pi) > 1e-10 ||
                  pose.position.latitude_rad != 0.5 || pose.altitude->altitude_m != 150 ||
                  std::abs(std::abs(*pose.heading_rad) - std::numbers::pi) > 1e-10))
        << "case 7";
    ASSERT_FALSE((inventory.tracks().at(a.id).history.back() != pose.position)) << "case 15";
    inventory.select(a.id, true);
    auto drawn = entity_primitives(inventory);
    ASSERT_FALSE((drawn.size() != 4 || drawn.front().id != b.id || drawn.back().label != "Meter" ||
                  !drawn.back().icon || drawn.back().height_m != 150))
        << "case 8";
    inventory.show_layer(2, false);
    inventory.show(b.id, false);
    ASSERT_FALSE((!entity_primitives(inventory).empty())) << "case 9";
    inventory.show_layer(2, true);
    next.timestamp_s = 4;
    next.altitude->reference = AltitudeReference::pressure;
    ASSERT_FALSE((interpolate_entity(a, next, 2).altitude->altitude_m != 100)) << "case 10";
    inventory.update({&next, 1});
    ASSERT_FALSE((entity_primitives(inventory).back().height_m != 0 ||
                  inventory.tracks().at(a.id).history.size() != 2))
        << "case 11";
    ASSERT_FALSE((!inventory.remove(a.id) || inventory.remove(a.id) ||
                  !entity_primitives(inventory).empty()))
        << "case 12";
    Aircraft source{};
    source.icao = "opaque-key";
    source.position = {0.2, 0.3};
    source.altitude = AircraftAltitude{20, AltitudeReference::mean_sea_level};
    auto report = airborne_entity(source, 4, 5);
    ASSERT_FALSE((report.id != source.icao ||
                  report.altitude->reference != AltitudeReference::mean_sea_level ||
                  report.position != source.position))
        << "case 13";
    inventory.clear();
    std::vector<Entity> batch(5000);
    for (unsigned i = 0; i < batch.size(); ++i)
        batch[i].id = std::to_string(i);
    inventory.update(batch);
    ASSERT_FALSE((entity_primitives(inventory).size() != 5000)) << "case 14";
}
