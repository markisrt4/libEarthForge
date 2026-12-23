#include "earthforge/benchmarks/frame_times.hpp"
#include <array>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>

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
}
