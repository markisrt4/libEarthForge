#pragma once
#include <cstddef>
#include <cstdint>

namespace earthforge {
/** @brief Outcome of the last submission attempt. */
enum class RenderHealth { idle, submitted, unsupported, failed };
/** @brief Per-renderer host counters. Resource counts describe last attempted input. */
struct RenderStatistics {
    RenderHealth health = RenderHealth::idle; ///< Last outcome.
    std::uint64_t submitted = 0;              ///< Accepted frames.
    std::uint64_t rejected = 0;               ///< Unsupported requests.
    std::uint64_t failed = 0;                 ///< Exceptions during submission.
    double last_frame_s = 0;                  ///< Host wall time including scene preparation.
    double longest_frame_s = 0;               ///< Maximum host duration.
    std::size_t vertices = 0;                 ///< Borrowed line and marker positions.
    std::size_t geometry_bytes = 0;           ///< Position payload, excluding driver allocations.
};
} // namespace earthforge
