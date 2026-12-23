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
/** @brief Lifetime window counters and latencies on the renderer thread. */
struct PresentationStatistics {
    std::uint64_t render_requests = 0;       ///< All host attempts, including failures.
    std::size_t presented_frames = 0;        ///< Successfully completed host swaps.
    std::uint64_t skipped_presentations = 0; ///< Accepted requests with no swap.
    double last_render_s = 0;                ///< Last host attempt including preparation and swaps.
    double last_swap_s = 0;                  ///< Last successful swap, retained across skips.
    double total_swap_s = 0;                 ///< Cumulative successful swap time.

    /** @brief Combine existing host and window profiler counters.
     * @param host Host submission snapshot.
     * @param drawn Accepted requests with at least one swap.
     * @param swaps Completed swaps, possibly several per request.
     * @param last_s Latest swap duration in seconds.
     * @param total_s Accumulated swap duration in seconds.
     * @return Snapshot for the same renderer lifetime.
     */
    static PresentationStatistics snapshot(RenderStatistics host, std::size_t drawn,
                                           std::size_t swaps, double last_s, double total_s) {
        return {host.submitted + host.rejected + host.failed,
                swaps,
                host.submitted - drawn,
                host.last_frame_s,
                last_s,
                total_s};
    }
};
/** @brief Cumulative native globe timings, including initial scene construction. */
struct GlobeStatistics {
    std::uint64_t frames = 0;            ///< Completed native frames.
    std::uint64_t boundary_hits = 0;     ///< Reused nonempty boundary snapshots.
    std::uint64_t boundary_rebuilds = 0; ///< Nonempty boundary geometry publications.
    std::uint64_t dash_updates = 0;      ///< Camera-dependent dash refreshes.
    double camera_s = 0;                 ///< Camera matrix preparation time.
    double geography_s = 0;              ///< Static geographic update time.
    double boundary_s = 0;               ///< Boundary rebuild and dash update time.
    double overlay_s = 0;                ///< Dynamic overlay preparation time.
    double traversal_s = 0;              ///< Native viewer frame wall time.
};
} // namespace earthforge
