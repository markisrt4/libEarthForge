#include "earthforge/benchmarks/frame_times.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace earthforge {
FrameTimes summarize(std::span<const double> samples_s) {
    if (samples_s.empty())
        throw std::invalid_argument("Missing frame samples");
    std::vector<double> sorted(samples_s.begin(), samples_s.end());
    for (double seconds : sorted)
        if (!std::isfinite(seconds) || seconds < 0)
            throw std::invalid_argument("Invalid frame duration");
    std::sort(sorted.begin(), sorted.end());
    auto rank = [&](std::size_t percent) { return sorted[(sorted.size() * percent - 1) / 100]; };
    return {rank(50), rank(95), rank(99), sorted.back()};
}
} // namespace earthforge
