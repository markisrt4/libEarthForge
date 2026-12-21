#include "earthforge/datasets/residency.hpp"
#include "earthforge/datasets/resource_executor.hpp"
#include <chrono>
#include <stdexcept>

using namespace earthforge;
namespace {
void check(bool value) {
    if (!value)
        throw std::runtime_error("Residency invariant failed");
}
} // namespace
int main() {
    Dataset a{"a", "credit", DatasetKind::imagery, "a"};
    Dataset b{"b", "credit", DatasetKind::imagery, "b"};
    a.decoded_bytes = 80;
    b.decoded_bytes = 40;
    // Catalog validates existing file paths without decoding raster data.
    a.path = b.path = std::filesystem::absolute(__FILE__).filename();
    a.coverage = AssetCoverage{-180, -90, 180, 90};
    b.coverage = AssetCoverage{-5, -5, 5, 5};
    Catalog images(std::filesystem::absolute(__FILE__).parent_path(), {a, b});
    check(!images.take_world_image(79));
    auto world = images.take_world_image(80);
    check(world && world->id == "a" && !images.take_world_image(100));
    check(images.preferred(DatasetKind::imagery)->id == "b");
    Residency residency(100);
    check(residency.admit(a));
    check(!residency.admit(a));
    check(!residency.admit(b));
    check(residency.release("a"));
    check(!residency.loaded("a"));
    check(!residency.admit(b));
    check(residency.used_bytes() == 80);
    residency.retired("a");
    check(residency.admit(b));
    check(residency.loaded("b"));
    check(residency.phase("b") == ResidencyPhase::resident);
    check(residency.release("b"));
    check(!residency.release("b"));
    residency.retired("b");
    check(residency.used_bytes() == 0);
    check(residency.admit(a));
    residency.retired("a");
    check(residency.used_bytes() == 0);
    ResourceExecutor executor(
        [](const Dataset&, std::stop_token) -> PreparedResource {
            return std::make_shared<int>(42);
        }, 1);
    check(executor.submit(a));
    check(!executor.submit(b));
    executor.cancel("a");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool completed = false;
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto result = executor.poll()) {
            check(result->id == "a" && !result->resource);
            completed = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    check(completed);
}
