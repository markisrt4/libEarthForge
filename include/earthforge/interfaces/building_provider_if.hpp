#pragma once
#include "earthforge/datasets/tile.hpp"
#include <optional>
#include <stop_token>

namespace earthforge {
/** @brief Synchronous building source on the calling thread. No retained request or workers. */
class BuildingProviderIf {
  public:
    /** @brief Release source resources after the last load returns. */
    virtual ~BuildingProviderIf();
    /** @brief Read a single attributed tile with cooperative cancellation.
     * @param key North-origin XYZ tile.
     * @param stop Caller cancellation signal checked before and during decoding.
     * @return Owned SI payload or null for unavailable coverage or cancellation.
     * @throws std::runtime_error Invalid content or I/O failure.
     */
    virtual std::optional<Tile<std::vector<Building>>> load(TileKey key,
                                                            std::stop_token stop = {}) = 0;
};
} // namespace earthforge
