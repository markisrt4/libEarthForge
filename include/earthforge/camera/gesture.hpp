#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace earthforge {
/** @brief Contact position in framebuffer pixels. */
struct GesturePoint {
    double x;
    double y;
};

/** @brief Relative camera intent, independent of input toolkit and backend. */
struct GestureMotion {
    double drag_x = 0;
    double drag_y = 0;
    double zoom = 0;
    double orbit_rad = 0;
    double tilt_rad = 0;
};

/** @brief Interpret one moved contact; the host owns contact identity and capture. */
inline GestureMotion interpret_gesture(unsigned contacts, GesturePoint before,
                                       GesturePoint after, double height_px,
                                       std::optional<GesturePoint> other = {}) {
    const double dx = after.x - before.x;
    const double dy = after.y - before.y;
    if (contacts == 1)
        return {.drag_x = dx, .drag_y = dy};
    if (contacts == 2 && other) {
        const double a = std::hypot(before.x - other->x, before.y - other->y);
        const double b = std::hypot(after.x - other->x, after.y - other->y);
        if (a <= 4 || b <= 4)
            return {};
        const double angle = std::atan2(after.y - other->y, after.x - other->x) -
                             std::atan2(before.y - other->y, before.x - other->x);
        return {.drag_x = dx / 2, .drag_y = dy / 2,
                .zoom = std::clamp(std::log2(b / a), -0.5, 0.5),
                .orbit_rad = -std::remainder(angle, 2 * std::numbers::pi)};
    }
    if (contacts == 3 && height_px > 0)
        return {.tilt_rad = dy * 3.0 / height_px};
    return {};
}
} // namespace earthforge
