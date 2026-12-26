#pragma once
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <osg/Stats>
#include <osgViewer/Viewer>

namespace earthforge::detail {
// Single-threaded viewer. Use the OSG stats ring and asynchronous GPU queries.
class GlobeStats {
    using Clock = std::chrono::steady_clock;
    Clock::time_point next_{};
    osg::ref_ptr<osg::Stats> camera_;
    bool sample_ = false;

  public:
    void enable(osgViewer::Viewer& viewer) {
        const auto* value = std::getenv("EARTHFORGE_ROAD_STATS");
        if (!value || std::string_view(value) != "1")
            return;
        viewer.getViewerStats()->collectStats("update", true);
        auto* camera = viewer.getCamera();
        if (!camera->getStats())
            camera->setStats(new osg::Stats("EarthForge camera"));
        camera_ = camera->getStats();
        camera_->collectStats("rendering", true);
        camera_->collectStats("gpu", true);
    }

    void before_draw() {
        if (!camera_)
            return;
        sample_ = Clock::now() >= next_;
        if (sample_)
            camera_->collectStats("scene", true);
    }

    void after_draw(osgViewer::Viewer& viewer) {
        if (!sample_)
            return;
        camera_->collectStats("scene", false);
        next_ = Clock::now() + std::chrono::seconds(2);
        const auto frame = viewer.getFrameStamp()->getFrameNumber();
        std::cerr << "osg_frame=" << frame;
        auto timing = [](osg::Stats& stats, const char* key, const char* label) {
            double seconds{};
            std::cerr << ' ' << label << "_ms=";
            if (stats.getAveragedAttribute(key, seconds))
                std::cerr << seconds * 1000;
            else
                std::cerr << "na";
        };
        timing(*viewer.getViewerStats(), "Update traversal time taken", "update");
        timing(*camera_, "Cull traversal time taken", "cull");
        timing(*camera_, "Draw traversal time taken", "draw");
        timing(*camera_, "GPU draw time taken", "gpu");
        auto scene = [&](const char* key, const char* label) {
            double value{};
            if (camera_->getAttribute(frame, key, value))
                std::cerr << ' ' << label << '=' << value;
        };
        scene("Visible number of drawables", "drawables");
        scene("Visible vertex count", "vertices");
        scene("Visible number of PrimitiveSets", "primitive_sets");
        scene("Visible number of GL_TRIANGLES", "triangles");
        scene("Visible number of GL_LINE_STRIP", "line_strips");
        scene("Number of StateGraphs", "state_graphs");
        scene("Visible number of render bins", "bins");
        std::cerr << '\n';
    }
};
} // namespace earthforge::detail
