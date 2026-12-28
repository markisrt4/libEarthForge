#pragma once
#include "road_batch.hpp"
#include <array>
#include <atomic>
#include <unordered_set>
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
    Counter input_lines{}, input_sets{}, output_lines{}, output_sets{};
    Counter gpu_lines{}, live_vertices{}, position_bytes{}, line_refs{};
    struct Level {
        Counter requests{}, live{}, retired{};
    };
    // regional_profile rejects archive levels beyond 30.
    std::array<Level, 31> levels{};
    void begin(unsigned lod) {
        ++levels.at(lod).requests;
        ++requests;
        ++active;
        auto highest = highest_lod.load();
        while (highest < lod && !highest_lod.compare_exchange_weak(highest, lod)) {}
    }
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
                  << " live_line_refs=" << line_refs.load()
                  << " gpu_lines=" << gpu_lines.load() << " live_line_vertices=" << live_vertices.load()
                  << " est_position_bytes=" << position_bytes.load() << '\n';
        std::cerr << "road_batch lines_before=" << input_lines.load()
                  << " lines_after=" << output_lines.load()
                  << " primitive_sets_before=" << input_sets.load()
                  << " primitive_sets_after=" << output_sets.load() << '\n';
        std::cerr << "road_lod=requests/live/retired";
        for (unsigned z = 0; z < levels.size(); ++z) {
            const auto& level = levels[z];
            if (const auto attempts = level.requests.load())
                std::cerr << " z" << z << '=' << attempts << '/' << level.live.load()
                          << '/' << level.retired.load();
        }
        std::cerr << '\n';
    }
};

// Attached only to a newly created drape wrapper. Never retains the tile itself.
class RoadPayloadStats final : public osg::Referenced {
    std::shared_ptr<RoadStats> stats_;
    std::uint64_t lines_ = 0, gpu_ = 0, vertices_ = 0, bytes_ = 0;

    RoadBatchCounts counts_;
    unsigned lod_;
    std::uint64_t refs_ = 0;
    using Lines = std::unordered_set<const osgEarth::LineDrawable*>;
    void count(osg::Node& node, Lines& seen) {
        if (auto* line = dynamic_cast<osgEarth::LineDrawable*>(&node)) {
            ++refs_;
            if (!seen.insert(line).second)
                return;
            ++lines_;
            const bool gpu = line->getUseGPU();
            gpu_ += gpu;
            const auto n = line->getNumVerts();
            vertices_ += n;
            // GPU strips have four copies each of current/previous/next Vec3.
            bytes_ += sizeof(osg::Vec3) * n * (gpu ? 12u : 1u);
        } else if (auto* group = node.asGroup()) {
            for (unsigned i = 0; i < group->getNumChildren(); ++i)
                count(*group->getChild(i), seen);
        }
    }

  public:
    RoadPayloadStats(std::shared_ptr<RoadStats> stats, unsigned lod, osg::Node& node,
                     RoadBatchCounts counts = {})
        : stats_(std::move(stats)), counts_(counts), lod_(lod) {
        Lines seen;
        count(node, seen);
        stats_->input_lines += counts_.lines;
        stats_->input_sets += counts_.primitives;
        stats_->output_lines += counts_.lines - counts_.removed;
        stats_->output_sets += counts_.primitives - counts_.removed;
        ++stats_->levels.at(lod_).live;
        stats_->line_refs += refs_;
        ++stats_->live;
        stats_->drawables += lines_;
        stats_->gpu_lines += gpu_;
        stats_->live_vertices += vertices_;
        stats_->position_bytes += bytes_;
    }
    ~RoadPayloadStats() override {
        stats_->output_lines -= counts_.lines - counts_.removed;
        stats_->output_sets -= counts_.primitives - counts_.removed;
        stats_->input_lines -= counts_.lines;
        stats_->input_sets -= counts_.primitives;
        --stats_->levels[lod_].live;
        ++stats_->levels[lod_].retired;
        stats_->line_refs -= refs_;
        --stats_->live;
        ++stats_->retired;
        stats_->drawables -= lines_;
        stats_->gpu_lines -= gpu_;
        stats_->live_vertices -= vertices_;
        stats_->position_bytes -= bytes_;
    }
};
} // namespace earthforge::detail
