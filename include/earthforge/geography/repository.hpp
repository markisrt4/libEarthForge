#pragma once
#include "earthforge/interfaces/vector_tile_provider_if.hpp"
#include <future>

namespace earthforge {
/** @brief Serialized asynchronous tile loading with immutable leases and bounded LRU retention. */
class FeatureRepository {
  public:
    /** @brief Lifetime counts including prefetch and negative lookups. */
    struct Statistics {
        std::size_t hits;     ///< Requests served from cache.
        std::size_t misses;   ///< Requests requiring provider access.
        std::size_t failures; ///< Failed tile attempts.
        std::size_t retries;  ///< Immediate retries.
    };
    /** @brief Read independent counters without stopping the worker.
     * @return Approximate concurrent totals.
     */
    Statistics statistics() const noexcept;
    /** @brief Create one worker. @param provider Exclusive source. @param budget_bytes Retained
     * payload budget. */
    explicit FeatureRepository(std::unique_ptr<VectorTileProviderIf> provider,
                               std::size_t budget_bytes = 64 * 1024 * 1024);
    /** @brief Cancel queued work and join before releasing the provider. */
    ~FeatureRepository();
    /** @brief Request visible tiles followed by optional adjacent cache warming.
     * @param visible XYZ keys for publication. @param stop Cancel this request.
     * @param prefetch Low-priority additional tiles excluded from the snapshot.
     * @return Future carrying immutable geography, null on cancellation or an exception on failure.
     * A mixed request can publish valid tiles while omitting failed neighbors.
     */
    std::future<std::shared_ptr<const Geography>> request(std::vector<TileKey> visible,
                                                          std::stop_token stop = {},
                                                          std::vector<TileKey> prefetch = {});

  private:
    /** @brief Worker state owned until shutdown completes.
     */
    struct State;
    std::unique_ptr<State> state_; ///< Exclusive queue, provider and cache ownership.
};
} // namespace earthforge
