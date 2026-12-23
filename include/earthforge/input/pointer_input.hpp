// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>
#include <optional>

namespace earthforge {

/// Track clicks in logical window units, converting only camera input to pixels.
struct PointerInput {
    /// Release classification for click and double-click handling.
    enum class Release { ignored, click, zoom_in, zoom_out };

    bool down = false;                ///< Active press.
    bool dragged = false;             ///< Movement occurred during press.
    bool reported = false;            ///< Accepted pan already reported.
    double x = 0;                     ///< Latest horizontal coordinate.
    double y = 0;                     ///< Latest vertical coordinate.
    double click_x = 0;               ///< Previous click horizontal coordinate.
    double click_y = 0;               ///< Previous click vertical coordinate.
    std::optional<double> last_click; ///< Previous click time in seconds.

    /** @brief Begin tracking a press.
     * @param px Horizontal logical coordinate.
     * @param py Vertical logical coordinate.
     */
    void press(double px, double py) {
        down = true;
        dragged = reported = false;
        x = px;
        y = py;
    }

    /** @brief Forward drag movement to a camera pan callback.
     * @tparam Pan Callable accepting right and up deltas and returning acceptance.
     * @param px Horizontal logical coordinate.
     * @param py Vertical logical coordinate.
     * @param pan Camera pan callback.
     * @return True only for the first accepted pan of this press.
     */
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

    /** @brief End a press and classify a click or double click.
     * @param px Horizontal logical coordinate.
     * @param py Vertical logical coordinate.
     * @param now Current monotonic time in seconds.
     * @param shift Whether to reverse double-click zoom.
     * @return Release classification.
     */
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

/** @brief Convert wheel movement to relative camera zoom.
 * @param steps Signed wheel steps.
 * @return Signed logarithmic zoom-level change.
 */
inline double wheel_zoom(double steps) {
    // MapView's wheel scale expressed in CameraControls zoom levels.
    return std::copysign(std::log2(2.0 / (1.0 + std::exp(-0.4 * std::abs(steps)))), steps);
}

} // namespace earthforge
