#pragma once
#include <span>

namespace earthforge {
/** @brief Host frame wall times in seconds, nearest-rank percentiles. */
struct FrameTimes {
    double median_s, p95_s, p99_s, worst_s; ///< Median, upper percentiles and maximum in seconds.
};
/** @brief Summarize measured frames without mutating source order.
 * @param samples_s Finite nonnegative wall times, excluding startup and warmup.
 * @return Timing distribution in seconds.
 * @throws std::invalid_argument Invalid or empty sample set.
 */
FrameTimes summarize(std::span<const double> samples_s);
} // namespace earthforge
