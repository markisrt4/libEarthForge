#include "../failure.hpp"
#include "earthforge/benchmarks/frame_times.hpp"
#include <array>
#include <limits>
#include <stdexcept>
using namespace earthforge;
int main() {
    std::array<double, 100> samples{};
    for (unsigned i = 0; i < samples.size(); ++i)
        samples[i] = 100 - i;
    auto stats = summarize(samples);
    if (stats.median_s != 50 || stats.p95_s != 95 || stats.p99_s != 99 || stats.worst_s != 100 ||
        samples.front() != 100)
        return earthforge::test_failure(1);
    samples.front() = std::numeric_limits<double>::quiet_NaN();
    try {
        summarize(samples);
        return earthforge::test_failure(2);
    } catch (const std::invalid_argument&) {
    }
    try {
        summarize({});
        return earthforge::test_failure(3);
    } catch (const std::invalid_argument&) {
    }
}
