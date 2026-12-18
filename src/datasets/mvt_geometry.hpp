#pragma once
#include "mvt.hpp"

namespace earthforge::mvt {
/** @brief Shared per-tile limits and cancellation state. */
struct Budget {
    std::stop_token stop;              ///< Caller cancellation.
    std::size_t words = 2000000;       ///< Packed integers remaining.
    std::size_t features = 50000;      ///< Source rows remaining.
    std::size_t parts = 50000;         ///< Source and clipped paths remaining.
    std::size_t metadata = 16777216;   ///< Attribute copy allowance in bytes.
};

/** @brief Decode signed deltas and emit clipped WGS84 fragments.
 * @param words Packed geometry integers. @param type MVT geometry enum.
 * @param extent Tile width in local units. @param key XYZ address.
 * @param source Selected metadata or null for validation only.
 * @param tile Destination. @param budget Remaining tile resources.
 * @param timing Stage counters in seconds.
 */
void geometry(const std::vector<std::uint32_t>& words, unsigned type, unsigned extent, TileKey key,
              const GeographicFeature* source, FeatureTile& tile, Budget& budget,
              VectorTiming& timing);
} // namespace earthforge::mvt
