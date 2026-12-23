#include "earthforge/datasets/residency.hpp"
#include "earthforge/datasets/residency_coordinator.hpp"
#include "earthforge/datasets/resource_executor.hpp"
#include <atomic>
#include <chrono>
#include <gtest/gtest.h>
#include <stdexcept>

using namespace earthforge;
namespace {
/// Parameterized residency tests using different byte budgets.
class ResidencyBudget : public testing::TestWithParam<unsigned> {};
TEST_P(ResidencyBudget, Transitions) {
    const auto source = std::filesystem::absolute(__FILE__);
    Dataset overview{"overview", "credit", DatasetKind::imagery, source.filename()};
    overview.coverage = AssetCoverage{-91, 41, -82, 49};
    overview.degrees_per_pixel = 1;
    overview.decoded_bytes = 20;
    auto coarse = overview;
    coarse.id = "coarse";
    coarse.coverage = AssetCoverage{-86, 42, -83, 45};
    coarse.degrees_per_pixel = 0.1;
    coarse.decoded_bytes = 40;
    auto fine = coarse;
    fine.id = "fine";
    fine.degrees_per_pixel = 0.01;
    Catalog catalog(source.parent_path(), {overview, coarse, fine});
    ASSERT_TRUE((!catalog.geographic_overview({*overview.coverage, 1, 19, 1})));
    ASSERT_TRUE(
        (catalog.geographic_overview({*overview.coverage, 1, 20, 1}) == &catalog.at("overview")));
    auto large = overview;
    large.decoded_bytes = 256ULL << 20;
    large.degrees_per_pixel = 0.001;
    Catalog bounded(source.parent_path(), {large});
    ASSERT_TRUE((!bounded.geographic_overview({*large.coverage, 1, 8ULL << 20, 1})));
    const auto* reduced = bounded.geographic_overview({*large.coverage, 1, 64ULL << 20, 1});
    ASSERT_TRUE(
        (reduced && reduced->overview_pixels == 2048 && reduced->decoded_bytes == (16ULL << 20)));
    ASSERT_TRUE((reduced->id != large.id && &bounded.at(reduced->id) == reduced));
    ASSERT_TRUE((bounded.at(large.id).decoded_bytes == large.decoded_bytes &&
                 bounded.at(large.id).degrees_per_pixel == large.degrees_per_pixel &&
                 !bounded.at(large.id).overview_pixels));
    const auto pair = bounded.select(DatasetKind::imagery,
                                     {{-85, 43, -84, 44}, 0.001, 272ULL << 20, 2, reduced->id});
    ASSERT_TRUE((pair.size() == 2 && pair.front() == reduced && pair.back()->id == large.id));
    auto adjacent = fine;
    adjacent.id = "adjacent";
    adjacent.coverage = AssetCoverage{-83, 42, -81, 45};
    Catalog neighbors(source.parent_path(), {overview, coarse, fine, adjacent});
    const auto selected =
        neighbors.select(DatasetKind::imagery, {{-85, 43, -82, 44}, 0.01, 100, 5, "overview"});
    ASSERT_TRUE((selected.size() == 3 && selected[0]->id == "overview" &&
                 selected[1]->id == "fine" && selected[2]->id == "adjacent"));
    {
        const auto budget = GetParam();
        Residency residency(budget);
        ResidencyCoordinator coordinator;
        AssetSelection view{{-85, 43, -84, 44}, 0.1, budget, 2, "overview"};
        auto step = [&] {
            return coordinator.reconcile(residency, catalog, DatasetKind::imagery, view);
        };
        auto initial = step();
        ASSERT_TRUE((initial.load.size() == 2 && initial.load.front().id == "overview"));
        ASSERT_TRUE((residency.loaded("overview") && residency.loaded("coarse")));
        view.degrees_per_pixel = 0.01;
        auto zoom = step();
        if (budget == 60) {
            ASSERT_TRUE((zoom.load.empty() && zoom.release == std::vector<std::string>{"coarse"}));
            ASSERT_TRUE((step().load.empty() && residency.used_bytes() == 60));
            ASSERT_TRUE((residency.phase("overview") == ResidencyPhase::resident));
            residency.retired("coarse");
            zoom = step();
        } else {
            ASSERT_TRUE((zoom.release.empty() && step().release.empty()));
            ASSERT_TRUE((residency.phase("coarse") == ResidencyPhase::resident));
        }
        ASSERT_TRUE((zoom.load.size() == 1 && zoom.load.front().id == "fine"));
        ASSERT_TRUE((residency.used_bytes() == budget));
        ASSERT_TRUE((residency.loaded("fine")));
        if (budget == 100) {
            ASSERT_TRUE((step().release == std::vector<std::string>{"coarse"}));
            residency.retired("coarse");
        }
        view.visible = {1, 1, 2, 2};
        ASSERT_TRUE((step().release == std::vector<std::string>{"fine"}));
        residency.retired("fine");
        ASSERT_TRUE((residency.used_bytes() == 20));
        view.visible = {-85, 43, -84, 44};
        ASSERT_TRUE((step().load.size() == 1));
        view.visible = {1, 1, 2, 2};
        ASSERT_TRUE((step().release == std::vector<std::string>{"fine"}));
        ASSERT_TRUE((!residency.loaded("fine") && residency.used_bytes() == 60));
        residency.retired("fine");
    }
}

INSTANTIATE_TEST_SUITE_P(Bytes, ResidencyBudget, testing::Values(60u, 100u));

TEST(Residency, GeographicTransitions) {
    const auto source = std::filesystem::absolute(__FILE__);
    Dataset north{"north", "credit", DatasetKind::imagery, source.filename()};
    north.coverage = AssetCoverage{10, 50, 20, 60};
    north.degrees_per_pixel = 0.1;
    north.decoded_bytes = 20;
    auto south = north;
    south.id = "south";
    south.coverage = AssetCoverage{130, -35, 140, -25};
    auto finer = south;
    finer.id = "finer";
    finer.degrees_per_pixel = 0.01;
    auto unknown = north;
    unknown.id = "unknown";
    unknown.coverage.reset();
    auto global = north;
    global.id = "global";
    global.coverage = AssetCoverage{-180, -90, 180, 90};
    Catalog catalog(source.parent_path(), {global, unknown, south, north, finer});
    ASSERT_TRUE((!catalog.geographic_overview({{-50, -10, -40, 0}, 0.1, 20, 1})));
    ASSERT_TRUE((catalog.take_world_image(20).has_value()));
    Residency residency(20);
    ResidencyCoordinator coordinator;
    AssetSelection view{*north.coverage, 0.1, 20, 1};
    auto step = [&] {
        const auto* fallback = catalog.geographic_overview(view);
        view.fallback_id = fallback ? fallback->id : "";
        return coordinator.reconcile(residency, catalog, DatasetKind::imagery, view);
    };
    auto plan = step();
    ASSERT_TRUE((plan.load.size() == 1 && plan.load.front().id == north.id));
    ASSERT_TRUE((residency.loaded(north.id)));
    view.visible = {135, -30, 145, -20};
    plan = step();
    ASSERT_TRUE((plan.release == std::vector<std::string>{north.id} && plan.load.empty()));
    ASSERT_TRUE((residency.used_bytes() == 20));
    residency.retired(north.id);
    plan = step();
    ASSERT_TRUE((plan.load.size() == 1 && plan.load.front().id == south.id));
    ASSERT_TRUE((residency.loaded(south.id)));
    // A new fallback must be able to displace a visible one at capacity.
    view.degrees_per_pixel = 0.01;
    ASSERT_TRUE((step().release == std::vector<std::string>{south.id}));
    residency.retired(south.id);
    plan = step();
    ASSERT_TRUE((plan.load.size() == 1 && plan.load.front().id == finer.id));
    ASSERT_TRUE((residency.loaded(finer.id)));
    view.visible = {-50, -10, -40, 0};
    ASSERT_TRUE((!catalog.geographic_overview(view)));
    plan = step();
    ASSERT_TRUE((plan.load.empty() && view.fallback_id.empty() &&
                 plan.release == std::vector<std::string>{finer.id}));
    residency.retired(finer.id);
    ASSERT_TRUE((residency.used_bytes() == 0));
}

TEST(Residency, ConcurrentPreparation) {
    std::atomic<int> started{0};
    std::atomic<bool> finish{false};
    ResourceExecutor pool(
        [&](const Dataset&, std::stop_token stop) -> PreparedResource {
            ++started;
            while (!finish && !stop.stop_requested())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return std::make_shared<int>(42);
        },
        2);
    Dataset first{"first", "credit", DatasetKind::imagery, "first"};
    Dataset second{"second", "credit", DatasetKind::imagery, "second"};
    ASSERT_TRUE((pool.submit(first) && !pool.submit(first) && pool.submit(second)));
    ASSERT_TRUE((!pool.submit(Dataset{"third", "credit", DatasetKind::imagery, "third"})));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (started < 2 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ASSERT_TRUE((started == 2));
    pool.cancel(first.id);
    finish = true;
    int completed = 0;
    while (completed < 2 && std::chrono::steady_clock::now() < deadline) {
        if (auto result = pool.poll()) {
            ASSERT_TRUE((bool(result->resource) == (result->id == second.id)));
            ++completed;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE((completed == 2));
}
} // namespace
TEST(Residency, EvictionAndCancellation) {
    Dataset a{"a", "credit", DatasetKind::imagery, "a"};
    Dataset b{"b", "credit", DatasetKind::imagery, "b"};
    a.decoded_bytes = 80;
    b.decoded_bytes = 40;
    // Catalog validates existing file paths without decoding raster data.
    a.path = b.path = std::filesystem::absolute(__FILE__).filename();
    a.coverage = AssetCoverage{-180, -90, 180, 90};
    b.coverage = AssetCoverage{-5, -5, 5, 5};
    Catalog images(std::filesystem::absolute(__FILE__).parent_path(), {a, b});
    ASSERT_TRUE((!images.take_world_image(79)));
    auto world = images.take_world_image(80);
    ASSERT_TRUE((world && world->id == "a" && !images.take_world_image(100)));
    ASSERT_TRUE((images.preferred(DatasetKind::imagery)->id == "b"));
    Residency residency(100);
    ASSERT_TRUE((residency.admit(a)));
    ASSERT_TRUE((!residency.admit(a)));
    ASSERT_TRUE((!residency.admit(b)));
    ASSERT_TRUE((residency.release("a")));
    ASSERT_TRUE((!residency.loaded("a")));
    ASSERT_TRUE((!residency.admit(b)));
    ASSERT_TRUE((residency.used_bytes() == 80));
    residency.retired("a");
    ASSERT_TRUE((residency.admit(b)));
    ASSERT_TRUE((residency.loaded("b")));
    ASSERT_TRUE((residency.phase("b") == ResidencyPhase::resident));
    ASSERT_TRUE((residency.release("b")));
    ASSERT_TRUE((!residency.release("b")));
    residency.retired("b");
    ASSERT_TRUE((residency.used_bytes() == 0));
    ASSERT_TRUE((residency.admit(a)));
    residency.retired("a");
    ASSERT_TRUE((residency.used_bytes() == 0));
    ResourceExecutor executor(
        [](const Dataset&, std::stop_token) -> PreparedResource {
            return std::make_shared<int>(42);
        },
        1);
    ASSERT_TRUE((executor.submit(a)));
    ASSERT_TRUE((!executor.submit(b)));
    executor.cancel("a");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool completed = false;
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto result = executor.poll()) {
            ASSERT_TRUE((result->id == "a" && !result->resource));
            completed = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE((completed));
}
