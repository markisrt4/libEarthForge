// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>
#include <optional>

namespace earthforge {

// Track clicks in logical window units, converting only camera input to pixels.
struct PointerInput {
    enum class Release { ignored, click, zoom_in, zoom_out };

    bool down = false;
    bool dragged = false;
    bool reported = false;
    double x = 0, y = 0;
    double click_x = 0, click_y = 0;
    std::optional<double> last_click;

    void press(double px, double py) {
        down = true;
        dragged = reported = false;
        x = px;
        y = py;
    }

    template <class Pan> bool move(double px, double py, Pan pan) {
        if (!down || (px == x && py == y))
            return false;
        const double right = x - px, up = py - y;
        x = px;
        y = py;
        dragged = true;
        last_click.reset();
        if (!pan(right, up) || reported)
            return false;
        reported = true;
        return true;
    }

    Release release(double px, double py, double now, bool shift) {
        if (!down)
            return Release::ignored;
        down = false;
        if (dragged || std::hypot(px - x, py - y) >= 8) {
            last_click.reset();
            return Release::ignored;
        }
        if (last_click && now - *last_click < 0.4 && std::hypot(px - click_x, py - click_y) < 8) {
            last_click.reset();
            return shift ? Release::zoom_out : Release::zoom_in;
        }
        last_click = now;
        click_x = px;
        click_y = py;
        return Release::click;
    }
};

inline double wheel_zoom(double steps) {
    // MapView's wheel scale expressed in CameraControls zoom levels.
    return std::copysign(std::log2(2.0 / (1.0 + std::exp(-0.4 * std::abs(steps)))), steps);
}

} // namespace earthforge
