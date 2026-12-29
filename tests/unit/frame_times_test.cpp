#include "earthforge/benchmarks/frame_times.hpp"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <vector>

/// Fixture for frame timing statistics regression tests.
class FrameTimesTest : public testing::Test {
  protected:
    /// Frame timing samples used by the fixture.
    std::array<double, 100> samples{};
    /// Initialize frame timing samples before each test.
    void SetUp() override {
        for (unsigned i = 0; i < samples.size(); ++i)
            samples[i] = 100 - i;
    }
};

TEST_F(FrameTimesTest, SummarizesDescendingSamples) {
    const auto stats = earthforge::summarize(samples);
    EXPECT_EQ(stats.median_s, 50);
    EXPECT_EQ(stats.p95_s, 95);
    EXPECT_EQ(stats.p99_s, 99);
    EXPECT_EQ(stats.worst_s, 100);
    EXPECT_EQ(samples.front(), 100);
}

TEST_F(FrameTimesTest, RejectsNonfiniteAndEmptySamples) {
    samples.front() = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(earthforge::summarize(samples), std::invalid_argument);
    EXPECT_THROW(earthforge::summarize({}), std::invalid_argument);
    samples.front() = -1;
    EXPECT_THROW(earthforge::summarize(samples), std::invalid_argument);
}

TEST(FrameTimesParity, PreservesIntegerNearestRanks) {
    for (std::size_t n = 1; n <= 512; ++n) {
        std::vector<double> values(n);
        for (std::size_t i = 0; i < n; ++i)
            values[i] = static_cast<double>(n - i);
        const auto stats = earthforge::summarize(values);
        EXPECT_DOUBLE_EQ(stats.median_s, double((n * 50 - 1) / 100 + 1));
        EXPECT_DOUBLE_EQ(stats.p95_s, double((n * 95 - 1) / 100 + 1));
        EXPECT_DOUBLE_EQ(stats.p99_s, double((n * 99 - 1) / 100 + 1));
        EXPECT_DOUBLE_EQ(stats.worst_s, double(n));
        EXPECT_DOUBLE_EQ(values.front(), double(n));
    }
}

TEST(FrameTimesParity, RetainsAllSamplesBeyondViewerLimit) {
    std::vector<double> samples(18000, 0);
    std::fill_n(samples.begin(), 180, 1.0);
    EXPECT_EQ(earthforge::summarize(samples).p99_s, 0);
    samples.push_back(2);
    const auto stats = earthforge::summarize(samples);
    EXPECT_EQ(stats.p99_s, 1);
    EXPECT_EQ(stats.worst_s, 2);
    samples.back() = std::numeric_limits<double>::infinity();
    EXPECT_THROW(earthforge::summarize(samples), std::invalid_argument);
}
