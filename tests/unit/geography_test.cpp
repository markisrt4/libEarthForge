#include "../fixtures/locations.hpp"
#include "earthforge/geography/repository.hpp"
#include "earthforge/layers/geographic_style.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <gtest/gtest.h>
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
TEST(Geography, CoordinatesTilesAndRepository) {
    constexpr auto pi = std::numbers::pi;
    for (const auto& [id, point, expected] : fixtures::locations()) {
        const auto keys = neighbourhood(point, expected.level, 0);
        if (keys.size() != 1 || keys.front().x != expected.x || keys.front().y != expected.y) {
            std::cerr << id << '\n';
            FAIL() << "case 23";
        }
        auto local = sample();
        local.extent = {{-pi, -pi / 2}, {pi, pi / 2}};
        local.content.front().paths = {{point}};
        local.content.front().data = CustomFeature{"site"};
        if (Geography({retain(local)}).nearby({point, 1}).size() != 1) {
            std::cerr << id << '\n';
            FAIL() << "case 24";
        }
    }
    auto tile = sample();
    ASSERT_FALSE((!invalid([] { tile_extent({2, 4, 0}); }) ||
                  neighbourhood({pi, 0}, 0, 3).size() != 1 ||
                  !tile_extent({1, 0, 0}).contains({-pi, 0})))
        << "case 1";
    auto roads = retain(tile);
    tile.content.push_back(tile.content.front());
    ASSERT_FALSE((!invalid([&] { retain(tile); }))) << "case 2";
    tile = sample();
    tile.attribution.clear();
    ASSERT_FALSE((!invalid([&] { retain(tile); }))) << "case 3";
    auto borders = retain_boundaries(
        {{{"Border", BoundaryKind::disputed, false, {{{0, 0}, {0, 1}}}}}, "Source"});
    Tile<std::vector<Building>> buildings{
        "cities",
        "City",
        {{0, 0}, {1, 1}},
        {{"tower", {{0, 0}, {0.1, 0}, {0.1, 0.1}, {0, 0}}, 100, 145}}};
    auto city = retain_buildings(buildings);
    buildings.content.front().roof_m = 75;
    ASSERT_FALSE((!invalid([&] { retain_buildings(buildings); }))) << "case 4";
    Geography scene({roads, borders, city});
    auto matches = scene.nearby({pi, 0}, 100, 10);
    ASSERT_FALSE((matches.size() != 1 || matches[0].feature().id != "A" ||
                  scene.credit() != "Source · City" ||
                  !scene.query({{-1, -1}, {1, 1}}, 10, MapFeature::freeway).empty() ||
                  !scene.nearby({pi, 0}, 100, 1).empty()))
        << "case 5";
    ASSERT_FALSE((scene.containing({0.08, 0.02}, 15).size() != 1 ||
                  !scene.containing({0.02, 0.08}, 15).empty()))
        << "case 13";
    auto high = geographic_draws(scene, {}, 14);
    ASSERT_FALSE((high.size() != 3 || !high.back().extrude ||
                  std::get<BuildingFeature>(high.back().feature->data).height_m != 45 ||
                  geographic_draws(scene, {}, 13).back().extrude))
        << "case 6";
    // Paint visibility must not remove retained geometry or its attribution.
    Theme style;
    style.set(MapFeature::buildings, {.visible = false});
    style.set(MapFeature::freeway, {.rgb = 0x121212, .width_px = 5}, 8);
    auto styled = geographic_draws(scene, style, 10);
    ASSERT_FALSE((styled.size() != 2 || styled.front().width_px != 5 ||
                  styled.front().rgb != 0x121212 || high.front().rgb == styled.front().rgb))
        << "case 7";
    ASSERT_FALSE((scene.containing({0.08, 0.02}, 15).size() != 1 ||
                  scene.credit() != "Source · City" || scene.nearby({-pi, 0}, 100, 10).size() != 1))
        << "case 25";
    auto provider = std::make_unique<Source>();
    auto* counter = provider.get();
    FeatureRepository repository(std::move(provider));
    constexpr TileKey key{1, 0, 0};
    auto first = repository.request({key, key}).get();
    ASSERT_FALSE((!first->nearby({{pi, 0}, 100}).empty() || !invalid([&] {
        scene.nearby({{0, 0}, NAN});
    }) || !invalid([&] {
        scene.nearby({{0, 2}, 1});
    }))) << "case 20";
    auto arc = sample();
    auto& road = arc.content.front();
    road.minimum_zoom = 30;
    road.paths = {{{-.5, .5}, {.5, .5}}};
    const double apex = std::atan(std::tan(.5) / std::cos(.5));
    auto lease = retain(arc);
    auto closest = Geography({lease, lease}).nearby({{0, apex + 1e-5}, 64, 3, "freeway", "sea"});
    ASSERT_FALSE((closest.size() != 1 || std::abs(closest.front().distance_m - 63.710088) > 1e-6 ||
                  closest.front().tile != lease || closest.front().feature().id != "A"))
        << "case 21";
    road.data = CustomFeature{"shop"};
    road.paths = {{{pi - 1e-5, 0}}};
    auto east = retain(arc);
    road.paths = {{{-pi + 2e-5, 0}}};
    auto west = retain(arc);
    arc.dataset_id = "other";
    Geography shops({west, retain(arc), east});
    auto sorted = shops.nearby({{pi, 0}, 200});
    ASSERT_FALSE((sorted.size() != 2 || sorted.front().tile != east ||
                  sorted.back().tile->dataset_id != "other" ||
                  sorted.front().distance_m >= sorted.back().distance_m ||
                  shops.nearby({{pi, 0}, 200, 1}).size() != 1 ||
                  !shops.nearby({{pi, 0}, 200, 0}).empty() ||
                  !shops.nearby({{pi, 0}, 200, 2, "shop", "missing"}).empty()))
        << "case 22";
    auto second = repository.request({key}).get();
    ASSERT_FALSE((counter->loads != 1 || first->tiles().size() != 1 ||
                  first->tiles()[0] != second->tiles()[0]))
        << "case 8";
    ++counter->version;
    auto next = repository.request({key}).get();
    ASSERT_FALSE((counter->loads != 2 || next->tiles()[0] == first->tiles()[0])) << "case 9";
    std::stop_source stop;
    stop.request_stop();
    ASSERT_FALSE((repository.request({key}, stop.get_token()).get())) << "case 10";
    ASSERT_THROW(repository.request({{1, 0, 1}}).get(), std::runtime_error) << "case 11";
    auto mixed = repository.request({{1, 0, 1}, key});
    auto good = repository.request({key});
    ASSERT_FALSE((mixed.get()->tiles().size() != 1 || good.get()->tiles()[0] != next->tiles()[0] ||
                  repository.statistics().retries != 2 || repository.statistics().failures != 4))
        << "case 13";
    counter->transient = true;
    auto request = [&] { return repository.request({{1, 1, 0}}).get(); };
    auto caller = std::async(std::launch::async, request);
    auto concurrent = request();
    ASSERT_FALSE((caller.get()->tiles().front() != concurrent->tiles().front() ||
                  repository.statistics().retries != 3 || repository.statistics().failures != 5))
        << "case 14";
    FeatureRepository uncached(std::make_unique<Source>(), 0);
    auto held = uncached.request({key}).get();
    ASSERT_FALSE((held->tiles()[0] == uncached.request({key}).get()->tiles()[0] ||
                  held->tiles()[0]->content.front().name != "Seam"))
        << "case 12";
}

TEST(Geography, MercatorTileBoundaryParity) {
    constexpr double pi = std::numbers::pi;
    for (unsigned level : {0u, 1u, 4u, 12u, 30u}) {
        const unsigned n = 1u << level;
        for (unsigned x : {0u, n / 2, n - 1}) {
            for (unsigned y : {0u, n / 2, n - 1}) {
                const auto bounds = tile_extent({level, x, y});
                const auto lon = [n](unsigned i) { return pi * (2.0 * i / n - 1); };
                const auto lat = [n](unsigned i) {
                    return std::atan(std::sinh(pi * (1 - 2.0 * i / n)));
                };
                EXPECT_DOUBLE_EQ(bounds.southwest.longitude_rad, lon(x));
                EXPECT_DOUBLE_EQ(bounds.northeast.longitude_rad, lon(x + 1));
                EXPECT_DOUBLE_EQ(bounds.southwest.latitude_rad, lat(y + 1));
                EXPECT_DOUBLE_EQ(bounds.northeast.latitude_rad, lat(y));
                for (double latitude_rad : {lat(y), lat(y + 1), -pi / 2, pi / 2,
                                            std::nextafter(lat(y), -pi / 2),
                                            std::nextafter(lat(y), pi / 2)}) {
                    for (double longitude_rad : {lon(x), lon(x + 1), -pi, pi}) {
                        const auto keys = neighbourhood({longitude_rad, latitude_rad}, level, 0);
                        ASSERT_EQ(keys.size(), 1u);
                        const auto old_x = int((longitude_rad / pi + 1) * 0.5 * n) % n;
                        const auto m = std::clamp(std::asinh(std::tan(latitude_rad)), -pi, pi);
                        const auto old_y = std::clamp(int((1 - m / pi) * 0.5 * n),
                                                      0, int(n) - 1);
                        EXPECT_EQ(keys.front().x, unsigned(old_x));
                        EXPECT_EQ(keys.front().y, unsigned(old_y));
                    }
                }
            }
        }
    }
}

TEST(Geography, SphericalBoundsAndProximity) {
    constexpr double pi = std::numbers::pi;
    constexpr double radius_m = 6371008.8;
    const GeographicExtent seam{{pi, -0.1}, {pi, 0.1}};
    EXPECT_TRUE(seam.contains({-pi, 0}));
    EXPECT_FALSE(seam.contains({0, 0}));
    const GeographicExtent invalid_bounds{{0, 0.1}, {1, -0.1}};
    EXPECT_FALSE(invalid_bounds.contains({0.5, 0}));

    auto tile = sample();
    tile.extent = {{-pi, -pi / 2}, {pi, pi / 2}};
    auto& feature = tile.content.front();
    feature.data = CustomFeature{"site"};
    feature.paths = {{{1, pi / 2}}};
    Geography polar({retain(tile)});
    EXPECT_EQ(polar.query({{-2, 1.5}, {-1, pi / 2}}, 10).size(), 1u);
    const auto pole = polar.nearby({{-1, pi / 2}, 0});
    ASSERT_EQ(pole.size(), 1u);
    EXPECT_DOUBLE_EQ(pole.front().distance_m, 0);
    EXPECT_EQ(polar.nearby({-1, pi / 2}, 0, 10).size(), 1u);

    feature.paths = {{{pi, 0}}};
    Geography singleton({retain(tile)});
    const auto same = singleton.nearby({{-pi, 0}, 0});
    ASSERT_EQ(same.size(), 1u);
    EXPECT_DOUBLE_EQ(same.front().distance_m, 0);
    EXPECT_EQ(singleton.nearby({-pi, 0}, 0, 10).size(), 1u);

    feature.data = RoadFeature{MapFeature::freeway, "", "", false, false, 0};
    feature.paths = {{{0, 0}, {pi, 0}}};
    Geography antipodal({retain(tile)});
    const auto hit = antipodal.nearby({{pi / 2, 0}, pi * radius_m});
    ASSERT_EQ(hit.size(), 1u);
    EXPECT_NEAR(hit.front().distance_m, pi * radius_m / 2, 1e-6);
}

TEST(Geography, SeamArcAndCoincidentEndpoints) {
    constexpr double pi = std::numbers::pi;
    constexpr double radius_m = 6371008.8;
    auto tile = sample();
    tile.content.front().paths = {{{pi - 0.1, 0}, {-pi + 0.1, 0}}};
    Geography crossing({retain(tile)});
    for (double seam : {-pi, pi}) {
        const auto hits = crossing.nearby({{seam, 0.01}, 0.02 * radius_m});
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_NEAR(hits.front().distance_m, 0.01 * radius_m, 1e-6);
    }

    tile.content.front().paths = {{{-pi + 0.01, 0}, {-pi + 0.01, 0}}};
    Geography point({retain(tile)});
    const GeographicPoint center{pi - 0.01, 0};
    EXPECT_TRUE(point.nearby(center, 0.019 * radius_m, 10).empty());
    EXPECT_EQ(point.nearby(center, 0.021 * radius_m, 10).size(), 1u);
    const auto hits = point.nearby({center, 0.021 * radius_m});
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_NEAR(hits.front().distance_m, 0.02 * radius_m, 1e-6);
}

TEST(Geography, PoleRowsWrapAtBothSeamAliases) {
    constexpr double pi = std::numbers::pi;
    for (double seam : {-pi, pi}) {
        for (double latitude : {-pi / 2, pi / 2}) {
            const auto keys = neighbourhood({seam, latitude}, 30, 0);
            ASSERT_EQ(keys.size(), 1u);
            EXPECT_EQ(keys.front().x, 0u);
            EXPECT_EQ(keys.front().y, latitude > 0 ? 0u : (1u << 30) - 1);
        }
    }
}
