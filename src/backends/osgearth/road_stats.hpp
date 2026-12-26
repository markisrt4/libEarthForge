#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <osg/Group>
#include <osgEarth/LineDrawable>

namespace earthforge::detail {
// Cumulative pager worker totals. Snapshots are approximate across concurrent jobs.
struct RoadStats {
    using Clock = std::chrono::steady_clock;
    using Counter = std::atomic<std::uint64_t>;
    Counter requests{}, active{}, cancelled{}, empty{}, built{}, elapsed_us{}, max_us{};
    Counter reads{}, decoded{}, selected{}, vertices{}, live{}, retired{}, drawables{};
    Counter gpu_lines{}, live_vertices{}, position_bytes{};
    std::atomic<unsigned> highest_lod{};
    Clock::time_point next{};

    void report(bool visible) {
        const auto now = Clock::now();
        if (now < next)
            return;
        next = now + std::chrono::seconds(2);
        const auto finished = built.load() + empty.load() + cancelled.load();
        std::cerr << "road_visible=" << visible << " requests=" << requests.load()
                  << " active=" << active.load() << " built=" << built.load()
                  << " empty=" << empty.load() << " cancelled=" << cancelled.load()
                  << " highest_lod=" << highest_lod.load()
                  << " tile_mean_ms=" << (finished ? elapsed_us.load() / (1000.0 * finished) : 0)
                  << " tile_max_ms=" << max_us.load() / 1000.0
                  << " source_reads=" << reads.load() << " decoded=" << decoded.load()
                  << " selected=" << selected.load() << " selected_vertices=" << vertices.load()
                  << " live_tiles=" << live.load() << " retired=" << retired.load()
                  << " live_line_drawables=" << drawables.load()
                  << " gpu_lines=" << gpu_lines.load() << " live_line_vertices=" << live_vertices.load()
                  << " est_position_bytes=" << position_bytes.load() << '\n';
    }
};

// Attached only to a newly created drape wrapper. Never retains the tile itself.
class RoadPayloadStats final : public osg::Referenced {
    std::shared_ptr<RoadStats> stats_;
    std::uint64_t lines_ = 0, gpu_ = 0, vertices_ = 0, bytes_ = 0;

    void count(osg::Node& node) {
        if (auto* line = dynamic_cast<osgEarth::LineDrawable*>(&node)) {
            ++lines_;
            const bool gpu = line->getUseGPU();
            gpu_ += gpu;
            const auto n = line->getNumVerts();
            vertices_ += n;
            // GPU strips have four copies each of current/previous/next Vec3.
            bytes_ += sizeof(osg::Vec3) * n * (gpu ? 12u : 1u);
        } else if (auto* group = node.asGroup()) {
            for (unsigned i = 0; i < group->getNumChildren(); ++i)
                count(*group->getChild(i));
        }
    }

  public:
    RoadPayloadStats(std::shared_ptr<RoadStats> stats, osg::Node& node) : stats_(std::move(stats)) {
        count(node);
        ++stats_->live;
        stats_->drawables += lines_;
        stats_->gpu_lines += gpu_;
        stats_->live_vertices += vertices_;
        stats_->position_bytes += bytes_;
    }
    ~RoadPayloadStats() override {
        --stats_->live;
        ++stats_->retired;
        stats_->drawables -= lines_;
        stats_->gpu_lines -= gpu_;
        stats_->live_vertices -= vertices_;
        stats_->position_bytes -= bytes_;
    }
};
} // namespace earthforge::detail
