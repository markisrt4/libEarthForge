#include "earthforge/diagnostics/render_statistics.hpp"
#include <gtest/gtest.h>

TEST(PresentationStatistics, ReportsFrameStatistics) {
    using earthforge::PresentationStatistics;
    earthforge::RenderStatistics host;
    const auto idle = PresentationStatistics::snapshot(host, 0, 0, 0, 0);
    ASSERT_FALSE((idle.render_requests || idle.presented_frames || idle.skipped_presentations ||
                  idle.last_render_s || idle.last_swap_s || idle.total_swap_s))
        << "case 1";

    host.submitted = 1;
    const auto skipped = PresentationStatistics::snapshot(host, 0, 0, 0, 0);
    ASSERT_FALSE((skipped.render_requests != 1 || skipped.presented_frames ||
                  skipped.skipped_presentations != 1))
        << "case 2";

    // One request swaps twice, another skips. Errors count only as attempts.
    host.submitted = 3;
    host.failed = 1;
    host.rejected = 1;
    host.last_frame_s = 0.001;
    const auto mixed = PresentationStatistics::snapshot(host, 1, 2, 0.003, 0.005);
    ASSERT_FALSE((mixed.render_requests != 5 || mixed.presented_frames != 2 ||
                  mixed.skipped_presentations != 2 || mixed.last_render_s != 0.001 ||
                  mixed.last_swap_s != 0.003 || mixed.total_swap_s != 0.005))
        << "case 3";
}
