#pragma once
#include <earthforge/backends/native.hpp>
#include <iostream>
#include <numbers>

inline int exercise_renderer(earthforge::RendererIf& renderer) {
    auto* camera = renderer.camera();
    if (!camera)
        return 2;
    constexpr double radians = std::numbers::pi / 180.0;
    earthforge::MapCamera view{{-83.0 * radians, 42.5 * radians}, 8.0, 0.0, 0.0};
    if (!camera->set_view(view))
        return 3;
    if (!renderer.render({640, 360}))
        return 4;
    view.zoom_level = 9.0;
    if (!camera->set_view(view))
        return 5;
    if (!renderer.render({640, 360}))
        return 6;
    const auto stats = renderer.statistics();
    std::cout << "Submitted frames: " << stats.submitted << '\n';
    return stats.submitted == 2 && stats.failed == 0 ? 0 : 7;
}
