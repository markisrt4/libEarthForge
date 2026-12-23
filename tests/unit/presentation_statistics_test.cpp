#include "../failure.hpp"
#include "earthforge/diagnostics/render_statistics.hpp"

int main() {
    using earthforge::PresentationStatistics;
    earthforge::RenderStatistics host;
    const auto idle = PresentationStatistics::snapshot(host, 0, 0, 0, 0);
    if (idle.render_requests || idle.presented_frames || idle.skipped_presentations ||
        idle.last_render_s || idle.last_swap_s || idle.total_swap_s)
        return earthforge::test_failure(1);

    host.submitted = 1;
    const auto skipped = PresentationStatistics::snapshot(host, 0, 0, 0, 0);
    if (skipped.render_requests != 1 || skipped.presented_frames ||
        skipped.skipped_presentations != 1)
        return earthforge::test_failure(2);

    // One request swaps twice, another skips. Errors count only as attempts.
    host.submitted = 3;
    host.failed = 1;
    host.rejected = 1;
    host.last_frame_s = 0.001;
    const auto mixed = PresentationStatistics::snapshot(host, 1, 2, 0.003, 0.005);
    if (mixed.render_requests != 5 || mixed.presented_frames != 2 ||
        mixed.skipped_presentations != 2 || mixed.last_render_s != 0.001 ||
        mixed.last_swap_s != 0.003 || mixed.total_swap_s != 0.005)
        return earthforge::test_failure(3);
}
