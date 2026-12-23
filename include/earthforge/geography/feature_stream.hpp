#pragma once
#include "earthforge/datasets/map_pack.hpp"
#include "earthforge/datasets/vector_pack.hpp"
#include "earthforge/geography/repository.hpp"
#include "earthforge/interfaces/renderer_if.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

namespace earthforge {
// Administrative boundaries remain the responsibility of the caller.
/** @brief Stream roads and buildings without replacing the caller boundary overlay.
 */
class FeatureStream {
    std::unique_ptr<FeatureRepository> regional_; ///< Regional road and building source.
    std::unique_ptr<FeatureRepository> national_; ///< Optional national corridor source.
    std::optional<TileKey> last_;                 ///< Center tile of the most recent request.
    std::future<std::shared_ptr<const Geography>> pending_; ///< Outstanding visible snapshot.
    using Clock = std::chrono::steady_clock;
    Clock::time_point started_ = Clock::now();  ///< Stream construction.
    Clock::time_point retry_at_{};              ///< Earliest retry of a failed view.
    unsigned retries_ = 0;                      ///< Delayed retries at this center.
    unsigned requests_ = 0;                     ///< Visible requests submitted.
    unsigned cancelled_ = 0;                    ///< Pending requests superseded.
    double first_s_ = -1;                       ///< Seconds to first accepted snapshot.
    std::shared_ptr<const Geography> snapshot_; ///< Latest accepted geographic snapshot.
    std::stop_source stop_;                     ///< Cancellation source for the current view.
  public:
    /** @brief Open the regional and optional national providers.
     * @param pack Archive paths borrowed during construction.
     */
    explicit FeatureStream(const MapPack& pack) {
        auto open = [&pack](const auto& file, bool corridors) {
            const auto stamp = std::filesystem::last_write_time(file).time_since_epoch();
            const auto ticks = std::chrono::duration_cast<std::chrono::nanoseconds>(stamp);
            const auto version = std::to_string(std::filesystem::file_size(file)) + "-" +
                                 std::to_string(ticks.count());
            const auto credit =
                corridors ? "U.S. Census Bureau · TIGER/Line" : pack.regional_credit;
            auto source = open_vector_pack(file, corridors ? "national" : "regional", version,
                                           credit, corridors, false);
            if (corridors)
                source = generalized_corridors(std::move(source));
            return std::make_unique<FeatureRepository>(std::move(source));
        };
        regional_ = open(pack.regional, false);
        if (!pack.national.empty())
            national_ = open(pack.national, true);
    }
    /** @brief Cancel outstanding requests before repositories join. */
    ~FeatureStream() { stop_.request_stop(); }
    /** @brief Inspect stream readiness. @return True after the first accepted snapshot. */
    bool ready() const noexcept { return first_s_ >= 0; }
    /** @brief Inspect the latest snapshot on the stream owner thread.
     * @return Shared immutable snapshot, or null before acceptance.
     */
    std::shared_ptr<const Geography> snapshot() const noexcept { return snapshot_; }
    /** @brief Report streaming and cache counters after a benchmark. */
    void report() const {
        std::cerr << "first_geography_s=" << first_s_ << " requests=" << requests_
                  << " superseded=" << cancelled_ << '\n';
        for (auto* repository : {regional_.get(), national_.get()}) {
            if (!repository)
                continue;
            auto stats = repository->statistics();
            std::cerr << (repository == regional_.get() ? "regional" : "national")
                      << " hits=" << stats.hits << " misses=" << stats.misses
                      << " failures=" << stats.failures << " retries=" << stats.retries << '\n';
        }
    }
    /** @brief Cancel obsolete requests and publish ready results without waiting.
     * @param renderer Destination on the renderer thread.
     * @param camera Current WGS84 center and zoom.
     * @param present Whether to submit shared geometry to the renderer.
     * @throws std::runtime_error Renderer rejected the snapshot.
     */
    void advance(RendererIf& renderer, MapCamera camera, bool present = true) {
        const auto z = static_cast<unsigned>(std::clamp(std::floor(camera.zoom_level), 2., 14.));
        const auto center = neighbourhood(camera.center, z, 0).front();
        const bool moved =
            !last_ || last_->x != center.x || last_->y != center.y || last_->level != z;
        if (moved || (retry_at_ != Clock::time_point{} && Clock::now() >= retry_at_)) {
            if (moved)
                retries_ = 0;
            retry_at_ = {};
            if (pending_.valid())
                ++cancelled_;
            ++requests_;
            stop_.request_stop();
            stop_ = std::stop_source{};
            auto& repository = national_ && z < 7 ? national_ : regional_;
            auto keys = neighbourhood(camera.center, z, 2);
            auto warm = neighbourhood(camera.center, z, 3);
            warm.erase(warm.begin(), warm.begin() + keys.size());
            pending_ = repository->request(std::move(keys), stop_.get_token(), std::move(warm));
            last_ = center;
        }
        if (pending_.valid() &&
            pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            std::shared_ptr<const Geography> scene;
            try {
                scene = pending_.get();
            } catch (...) {
                // Keep the renderer lease. Never log precise tile addresses by default.
                std::cerr << "Geography request failed, retaining previous snapshot\n";
                if (retries_ < 2)
                    retry_at_ = Clock::now() + std::chrono::seconds(1 << retries_++);
                return;
            }
            if (scene) {
                if (present && !renderer.set_geography(scene))
                    throw std::runtime_error("Backend rejected shared features");
                snapshot_ = std::move(scene);
                if (first_s_ < 0)
                    first_s_ = std::chrono::duration<double>(Clock::now() - started_).count();
            }
        }
    }
};
} // namespace earthforge
