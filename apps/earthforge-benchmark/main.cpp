#include "earthforge/backends/native.hpp"
#include "earthforge/benchmarks/frame_times.hpp"
#include <charconv>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <vector>

using namespace earthforge;
namespace {
using Clock = std::chrono::steady_clock;
constexpr Viewport viewport{1280, 720};
constexpr int measured = 360;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}
BoundaryLayer fixture() {
    BoundaryLayer layer;
    BoundarySnapshot scene{{}, "EarthForge synthetic grid v1"};
    for (auto kind : {BoundaryKind::country, BoundaryKind::disputed, BoundaryKind::state}) {
        BoundaryRegion region{"Grid", kind, false, {}};
        for (int row = -8; row <= 8; ++row) {
            Polyline line;
            for (int col = -32; col <= 32; ++col) {
                const double x = col * 0.002, y = row * 0.004;
                if (kind == BoundaryKind::country)
                    line.push_back({x, y});
                else if (kind == BoundaryKind::state)
                    line.push_back({y, x});
                else
                    line.push_back({x, y + 0.001 * std::sin(col * 0.5) + 0.002});
            }
            region.paths.push_back(std::move(line));
        }
        scene.regions.push_back(std::move(region));
    }
    layer.replace(std::move(scene));
    return layer;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 3 && argc != 4) {
        std::cerr << "Expected GPU and driver descriptions and optional entity count (0-5000)\n";
        return 2;
    }
    unsigned count = 0;
    if (argc == 4) {
        const std::string_view input(argv[3]);
        const auto end = input.data() + input.size();
        const auto parsed = std::from_chars(input.data(), end, count);
        if (parsed.ec != std::errc{} || parsed.ptr != end || count > 5000)
            throw std::invalid_argument("Expected 0-5000 entities");
    }
    Entities entities;
    std::vector<Entity> batch(count);
    for (unsigned i = 0; i < count; ++i) {
        batch[i].id = std::to_string(i);
        batch[i].update_hz = 60;
    }
    auto layer = fixture();
    std::string credit;
    auto publish = [&](std::string_view value) {
        if (value != credit)
            std::cerr << value << '\n';
        credit = value;
    };
    const auto startup = Clock::now();
#if defined(EARTHFORGE_MAPLIBRE)
    auto renderer = make_maplibre(publish, [](Viewport size, std::span<const unsigned char> image) {
        if (image.size() != size.width_px * size.height_px * 4)
            throw std::runtime_error("Invalid readback size");
    });
    constexpr auto mode = "maplibre-rgba-readback";
#elif defined(EARTHFORGE_OSGEARTH)
    auto renderer = make_osgearth(publish);
    constexpr auto mode = "osgearth-window";
#elif defined(EARTHFORGE_CESIUM)
    auto renderer = make_cesium_native(publish);
    constexpr auto mode = "cesium-geospatial-osg-window";
#endif
    auto* camera = renderer->camera();
    if (!camera || !renderer->capabilities().styled_boundaries)
        throw std::runtime_error("Required camera or boundary capability unavailable");
    auto frame = [&](int index) {
        const double phase = 2 * std::numbers::pi * index / measured;
        const MapCamera pose{{0.01 * std::sin(phase), 0.005 * std::cos(phase)},
                             7 + std::sin(phase),
                             0.25 * std::sin(phase),
                             0.3};
        for (unsigned i = 0; i < count; ++i) {
            const double angle = i * 2.399963 + phase;
            const double radius = 0.025 * std::sqrt((i + 1.0) / count);
            batch[i].timestamp_s = index / 60.0;
            batch[i].position = {radius * std::cos(angle), radius * std::sin(angle)};
        }
        entities.update(batch);
        if (!camera->set_view(pose) || !renderer->render_entities(viewport, entities, &layer) ||
            credit != layer.snapshot().attribution)
            throw std::runtime_error("Rejected frame or missing attribution");
    };
    frame(0);
    const double first_s = elapsed(startup);
    for (int i = 0; i < 30; ++i)
        frame(0);
    std::vector<double> samples;
    samples.reserve(measured);
    const auto cpu = std::clock();
    for (int i = 0; i < measured; ++i) {
        auto start = Clock::now();
        frame(i);
        samples.push_back(elapsed(start));
    }
    const auto end = std::clock();
    rusage usage{};
    if (cpu == std::clock_t(-1) || end == std::clock_t(-1) || getrusage(RUSAGE_SELF, &usage))
        throw std::runtime_error("Process counters unavailable");
    const auto stats = summarize(samples);
    std::cout << std::setprecision(10) << "mode=" << mode << " gpu=" << std::quoted(argv[1])
              << " driver=" << std::quoted(argv[2]) << " dataset=grid-v1 viewport=1280x720"
              << " entities=" << count << " warmup=30 frames=" << measured << " first_s=" << first_s
              << " p50_s=" << stats.median_s << " p95_s=" << stats.p95_s << " p99_s=" << stats.p99_s
              << " worst_s=" << stats.worst_s << " cpu_s=" << double(end - cpu) / CLOCKS_PER_SEC
              << " peak_rss_bytes=" << usage.ru_maxrss * 1024LL << '\n';
} catch (const std::exception& error) {
    std::cerr << "Benchmark incomplete. " << error.what() << '\n';
    return 1;
}
