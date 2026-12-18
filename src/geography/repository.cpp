#include "earthforge/geography/repository.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace earthforge {
namespace {
/** @brief Ordered XYZ cache identity within a dataset revision.
 */
using Key = std::tuple<unsigned, unsigned, unsigned>;
/** @brief Normalize a provider address.
 * @param key North-origin tile.
 * @return Level, column and row.
 */
Key identity(TileKey key) { return {key.level, key.x, key.y}; }
/** @brief Estimate retained capacity including attribute storage.
 * @param tile Decoded payload.
 * @return Estimated bytes excluding cache overhead.
 */
std::size_t bytes(const FeatureTile& tile) {
    std::size_t size = sizeof(tile) + tile.dataset_id.capacity() + tile.attribution.capacity() +
                       tile.content.capacity() * sizeof(GeographicFeature);
    for (const auto& f : tile.content) {
        size += f.id.capacity() + f.name.capacity() + f.paths.capacity() * sizeof(Polyline);
        for (const auto& p : f.paths)
            size += p.capacity() * sizeof(GeographicPoint);
        for (const auto& [k, v] : f.attributes)
            size += 128 + k.capacity() + v.capacity();
        if (auto r = std::get_if<RoadFeature>(&f.data))
            size += r->reference.capacity() + r->surface.capacity();
        if (auto b = std::get_if<BuildingFeature>(&f.data))
            size += b->material.capacity() + b->roof_shape.capacity();
        if (auto p = std::get_if<PoliticalFeature>(&f.data))
            size += p->left.capacity() + p->right.capacity();
        if (auto c = std::get_if<CustomFeature>(&f.data))
            size += c->category.capacity();
    }
    return size;
}
} // namespace
/** @brief Serialize provider access and cache mutation on one worker. Only the pending queue is
 * shared with callers.
 */
struct FeatureRepository::State {
    /** @brief One queued snapshot request and its optional cache warming pass.
     */
    struct Job {
        std::vector<TileKey> visible;  ///< Keys included in the snapshot.
        std::vector<TileKey> prefetch; ///< Cache warming keys excluded from the snapshot.
        std::stop_token stop;          ///< Caller cancellation token.
        std::promise<std::shared_ptr<const Geography>>
            result; ///< Snapshot, null on cancellation, or a provider exception.
    };
    /** @brief Cached lookup tied to the eviction list.
     */
    struct Item {
        FeatureLease tile;            ///< Empty for a cached coverage miss.
        std::size_t size;             ///< Charge in bytes including entry overhead.
        std::list<Key>::iterator age; ///< Stable position in the recency list.
    };
    std::unique_ptr<VectorTileProviderIf> provider; ///< Source accessed exclusively by the worker.
    std::size_t budget = 0;                         ///< Retention limit in bytes.
    std::size_t used = 0;                           ///< Current cache charge in bytes.
    std::string revision;              ///< Provider generation shared by all cached entries.
    std::list<Key> ages;               ///< Most recently accessed key first.
    std::map<Key, Item> cache;         ///< Positive and negative lookups by XYZ key.
    std::mutex mutex;                  ///< Protects queue access during submission and dispatch.
    std::condition_variable_any ready; ///< Wakes the worker on submission or shutdown.
    std::deque<Job> jobs;              ///< Pending visible requests in submission order.
    std::atomic_size_t hits{};         ///< Lifetime cache hits, including coverage misses.
    std::atomic_size_t misses{};       ///< Lifetime lookups not present in the cache.
    std::atomic_size_t failures{};     ///< Lifetime non-cancelled provider load failures.
    std::atomic_size_t retries{};      ///< Lifetime immediate retry attempts.
    std::jthread worker; ///< Declared last so it joins before dependent storage is destroyed.

    /** @brief Promote a hit or load a tile and evict older entries to fit the budget.
     * @param key Requested XYZ address.
     * @param stop Combined shutdown and request cancellation.
     * @return Shared payload or an empty lease for missing or cancelled loads.
     */
    FeatureLease fetch(TileKey key, std::stop_token stop) {
        const auto id = identity(key);
        if (auto it = cache.find(id); it != cache.end()) {
            ++hits;
            ages.splice(ages.begin(), ages, it->second.age);
            return it->second.tile;
        }
        ++misses;
        FeatureLease tile;
        for (unsigned attempt = 0; !stop.stop_requested(); ++attempt) {
            try {
                auto raw = provider->load(key, stop);
                if (raw && !stop.stop_requested())
                    tile = retain(std::move(*raw));
                break;
            } catch (const std::exception&) {
                if (stop.stop_requested())
                    return {};
                ++failures;
                if (attempt != 0)
                    throw;
                ++retries;
            }
        }
        if (stop.stop_requested())
            return {};
        const auto cost = 256 + (tile ? bytes(*tile) : 0);
        if (cost <= budget) {
            while (used > budget - cost) {
                used -= cache.at(ages.back()).size;
                cache.erase(ages.back());
                ages.pop_back();
            }
            ages.push_front(id);
            cache.emplace(id, Item{tile, cost, ages.begin()});
            used += cost;
        }
        return tile;
    }
    /** @brief Publish visible tiles before warming the cache. Forward load errors through the
     * promise.
     * @param shutdown Worker stop request that also releases queued callers.
     */
    void run(std::stop_token shutdown) {
        while (true) {
            std::unique_lock lock(mutex);
            ready.wait(lock, shutdown, [&] { return !jobs.empty(); });
            if (shutdown.stop_requested()) {
                for (auto& job : jobs)
                    job.result.set_value(nullptr);
                return;
            }
            auto job = std::move(jobs.front());
            jobs.pop_front();
            lock.unlock();
            std::stop_source cancel;
            std::stop_callback quit(shutdown, [&] { cancel.request_stop(); });
            std::stop_callback aborted(job.stop, [&] { cancel.request_stop(); });
            try {
                const auto current = provider->revision();
                if (current.empty())
                    throw std::runtime_error("Missing dataset revision");
                if (current != revision) {
                    cache.clear();
                    ages.clear();
                    used = 0;
                    revision = current;
                }
                std::vector<FeatureLease> tiles;
                std::set<Key> seen;
                std::exception_ptr failure;
                for (auto k : job.visible) {
                    if (cancel.stop_requested())
                        break;
                    if (!seen.insert(identity(k)).second)
                        continue;
                    try {
                        if (auto tile = fetch(k, cancel.get_token()))
                            tiles.push_back(std::move(tile));
                    } catch (const std::runtime_error&) {
                        failure = std::current_exception();
                    } catch (const std::invalid_argument&) {
                        failure = std::current_exception();
                    }
                }
                if (failure && tiles.empty() && !cancel.stop_requested())
                    std::rethrow_exception(failure);
                std::shared_ptr<const Geography> snapshot;
                if (!cancel.stop_requested())
                    snapshot = std::make_shared<const Geography>(std::move(tiles));
                if (provider->revision() != revision)
                    throw std::runtime_error("Dataset changed during request");
                job.result.set_value(cancel.stop_requested() ? nullptr : std::move(snapshot));
            } catch (...) {
                job.result.set_exception(std::current_exception());
                continue;
            }
            for (auto key : job.prefetch) {
                {
                    std::lock_guard guard(mutex);
                    if (!jobs.empty() || cancel.stop_requested())
                        break;
                }
                try {
                    fetch(key, cancel.get_token());
                } catch (...) {
                    continue;
                }
            }
        }
    }
};
FeatureRepository::FeatureRepository(std::unique_ptr<VectorTileProviderIf> provider,
                                     std::size_t budget_bytes)
    : state_(std::make_unique<State>()) {
    if (!provider)
        throw std::invalid_argument("Missing vector provider");
    state_->provider = std::move(provider);
    state_->budget = budget_bytes;
    state_->worker = std::jthread([s = state_.get()](std::stop_token stop) { s->run(stop); });
}
FeatureRepository::~FeatureRepository() = default;
FeatureRepository::Statistics FeatureRepository::statistics() const noexcept {
    return {state_->hits.load(), state_->misses.load(), state_->failures.load(),
            state_->retries.load()};
}
std::future<std::shared_ptr<const Geography>>
FeatureRepository::request(std::vector<TileKey> visible, std::stop_token stop,
                           std::vector<TileKey> prefetch) {
    if (visible.size() > 4096 || prefetch.size() > 4096)
        throw std::invalid_argument("Excessive tile request");
    for (auto k : visible)
        tile_extent(k);
    for (auto k : prefetch)
        tile_extent(k);
    State::Job job{std::move(visible), std::move(prefetch), stop, {}};
    auto future = job.result.get_future();
    {
        std::lock_guard guard(state_->mutex);
        std::erase_if(state_->jobs, [](State::Job& pending) {
            if (!pending.stop.stop_requested())
                return false;
            pending.result.set_value(nullptr);
            return true;
        });
        if (state_->jobs.size() >= 32)
            throw std::runtime_error("Geography queue full");
        state_->jobs.push_back(std::move(job));
    }
    state_->ready.notify_one();
    return future;
}
} // namespace earthforge
