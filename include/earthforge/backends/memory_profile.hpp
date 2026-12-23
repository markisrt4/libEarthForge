#pragma once
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace earthforge {
/** @brief Resource policy for streamed geographic presentation. */
struct MemoryProfile {
    std::uint64_t imagery_bytes = 256ULL * 1024 * 1024; ///< Estimated decoded imagery budget.
    unsigned terrain_workers = 2;                       ///< Terrain loading concurrency.
    unsigned node_workers = 2;                          ///< Node paging concurrency.
    unsigned merges_per_frame = 2;                      ///< Maximum tile merges per frame.
};
/** @brief Resolve a named startup resource policy.
 * @param name Low, balanced or performance (lowercase).
 * @return Resource policy, or throws for an unknown name.
 */
inline MemoryProfile memory_profile(std::string_view name) {
    if (name == "low")
        return {256ULL * 1024 * 1024, 1, 2, 1};
    if (name == "balanced")
        return {};
    if (name == "performance")
        return {512ULL * 1024 * 1024, 4, 6, 4};
    throw std::invalid_argument("Unknown memory profile");
}
} // namespace earthforge
