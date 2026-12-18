#pragma once
#include <span>

namespace earthforge {
/** @brief Host frame wall times in seconds, nearest-rank percentiles. */
struct FrameTimes {
    double median_s; ///< Median frame duration in seconds.
    double p95_s;    ///< 95th percentile frame duration in seconds.
    double p99_s;    ///< 99th percentile frame duration in seconds.
    double worst_s;  ///< Maximum frame duration in seconds.
};
/** @brief Summarize measured frames without mutating source order.
 * @param samples_s Finite nonnegative wall times, excluding startup and warmup.
 * @return Timing distribution in seconds.
 * @throws std::invalid_argument Invalid or empty sample set.
 */
FrameTimes summarize(std::span<const double> samples_s);
} // namespace earthforge
