#include "earthforge/benchmarks/frame_times.hpp"
#include <mathforge/statistics/descriptive.hpp>
#include <cmath>
#include <stdexcept>

namespace earthforge {
FrameTimes summarize(std::span<const double> samples_s) {
    if (samples_s.empty())
        throw std::invalid_argument("Missing frame samples");
    for (double seconds : samples_s)
        if (!std::isfinite(seconds) || seconds < 0)
            throw std::invalid_argument("Invalid frame duration");
    const auto stats = mathforge::summarize(samples_s);
    return {stats.p50, stats.p95, stats.p99, stats.maximum};
}
} // namespace earthforge
