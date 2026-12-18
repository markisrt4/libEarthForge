#include "../failure.hpp"
#include "earthforge/geography/repository.hpp"
#include "earthforge/layers/geographic_style.hpp"
#include <atomic>
#include <cmath>
#include <numbers>
#include <stdexcept>

using namespace earthforge;
namespace {
FeatureTile sample() {
    GeographicFeature f;
    f.id = "A";
    f.name = "Seam";
    f.data = RoadFeature{MapFeature::freeway, "R1", "paved", true, false, 1};
    f.paths = {{{3.12, 0}, {-3.12, 0.1}}};
    f.minimum_zoom = 2;
    return {"roads", "Source", {{-std::numbers::pi, -1}, {std::numbers::pi, 1}}, {f}};
}
/** @brief Count loads and simulate revision changes and read failures.
 */
struct Source final : VectorTileProviderIf {
    std::atomic<bool> transient = false;          ///< Fail the next attempt once.
    std::atomic<unsigned> loads = 0, version = 0; ///< Load count and simulated source generation.
    /** @brief Read the synthetic generation.
     * @return Decimal version string.
     */
    std::string revision() const override { return std::to_string(version.load()); }
    /** @brief Supply a seam-crossing road or fail on row one.
     * @param key Requested address.
     * @param stop Cancellation token.
     * @return Fixture tile unless cancelled.
     */
    std::optional<FeatureTile> load(TileKey key, std::stop_token stop) override {
        if (stop.stop_requested())
            return {};
        ++loads;
        if (transient.exchange(false) || key.y == 1)
            throw std::runtime_error("Synthetic failure");
        return sample();
    }
};
bool invalid(auto operation) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}
} // namespace
int main() {
    constexpr auto pi = std::numbers::pi;
    auto tile = sample();
    if (!invalid([] { tile_extent({2, 4, 0}); }) || neighbourhood({pi, 0}, 0, 3).size() != 1 ||
        !tile_extent({1, 0, 0}).contains({-pi, 0}))
        return test_failure(1);
    auto roads = retain(tile);
    tile.content.push_back(tile.content.front());
    if (!invalid([&] { retain(tile); }))
        return test_failure(2);
    tile = sample();
    tile.attribution.clear();
    if (!invalid([&] { retain(tile); }))
        return test_failure(3);
    auto borders = retain_boundaries(
        {{{"Border", BoundaryKind::disputed, false, {{{0, 0}, {0, 1}}}}}, "Source"});
    Tile<std::vector<Building>> buildings{
        "cities",
        "City",
        {{0, 0}, {1, 1}},
        {{"tower", {{0, 0}, {0.1, 0}, {0.1, 0.1}, {0, 0}}, 100, 145}}};
    auto city = retain_buildings(buildings);
    buildings.content.front().roof_m = 75;
    if (!invalid([&] { retain_buildings(buildings); }))
        return test_failure(4);
    Geography scene({roads, borders, city});
    auto matches = scene.nearby({pi, 0}, 100, 10);
    if (matches.size() != 1 || matches[0].feature().id != "A" ||
        scene.credit() != "Source · City" ||
        !scene.query({{-1, -1}, {1, 1}}, 10, MapFeature::freeway).empty() ||
        !scene.nearby({pi, 0}, 100, 1).empty())
        return test_failure(5);
    if (scene.containing({0.08, 0.02}, 15).size() != 1 ||
        !scene.containing({0.02, 0.08}, 15).empty())
        return test_failure(13);
    auto high = geographic_draws(scene, {}, 14);
    if (high.size() != 3 || !high.back().extrude ||
        std::get<BuildingFeature>(high.back().feature->data).height_m != 45 ||
        geographic_draws(scene, {}, 13).back().extrude)
        return test_failure(6);
    Theme style;
    style.set(MapFeature::buildings, {.visible = false});
    style.set(MapFeature::freeway, {.rgb = 0x121212, .width_px = 5}, 8);
    auto styled = geographic_draws(scene, style, 10);
    if (styled.size() != 2 || styled.front().width_px != 5 || styled.front().rgb != 0x121212 ||
        high.front().rgb == styled.front().rgb)
        return test_failure(7);
    auto provider = std::make_unique<Source>();
    auto* counter = provider.get();
    FeatureRepository repository(std::move(provider));
    constexpr TileKey key{1, 0, 0};
    auto first = repository.request({key, key}).get();
    auto second = repository.request({key}).get();
    if (counter->loads != 1 || first->tiles().size() != 1 ||
        first->tiles()[0] != second->tiles()[0])
        return test_failure(8);
    ++counter->version;
    auto next = repository.request({key}).get();
    if (counter->loads != 2 || next->tiles()[0] == first->tiles()[0])
        return test_failure(9);
    std::stop_source stop;
    stop.request_stop();
    if (repository.request({key}, stop.get_token()).get())
        return test_failure(10);
    try {
        repository.request({{1, 0, 1}}).get();
        return test_failure(11);
    } catch (const std::runtime_error&) {
    }
    auto mixed = repository.request({{1, 0, 1}, key});
    auto good = repository.request({key});
    if (mixed.get()->tiles().size() != 1 || good.get()->tiles()[0] != next->tiles()[0] ||
        repository.statistics().retries != 2 || repository.statistics().failures != 4)
        return test_failure(13);
    counter->transient = true;
    auto request = [&] { return repository.request({{1, 1, 0}}).get(); };
    auto caller = std::async(std::launch::async, request);
    auto concurrent = request();
    if (caller.get()->tiles().front() != concurrent->tiles().front() ||
        repository.statistics().retries != 3 || repository.statistics().failures != 5)
        return test_failure(14);
    FeatureRepository uncached(std::make_unique<Source>(), 0);
    auto held = uncached.request({key}).get();
    if (held->tiles()[0] == uncached.request({key}).get()->tiles()[0] ||
        held->tiles()[0]->content.front().name != "Seam")
        return test_failure(12);
}
