// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <numbers>

namespace earthforge {

/// Contact lifecycle; cancel clears the entire gesture.
enum class PointerPhase { down, move, up, cancel };

/// One contact event in logical window coordinates.
struct PointerEvent {
    std::int64_t id;    ///< Contact identity.
    PointerPhase phase; ///< Lifecycle transition.
    double x;           ///< Horizontal coordinate, positive right.
    double y;           ///< Vertical coordinate, positive down.
};

/// Relative gesture in logical window units; rotation is clockwise radians.
struct GestureDelta {
    double right = 0;    ///< Camera translation right in logical units.
    double up = 0;       ///< Camera translation up in logical units.
    double zoom = 0;     ///< Logarithmic zoom-level change.
    double rotation = 0; ///< Clockwise twist in radians.
    double pitch = 0;    ///< Relative pitch in radians; upward swipe increases pitch.
};

/// Recognize translation, pinch and twist without a renderer or window system.
/// Contact changes establish a new baseline and never emit camera movement.
class GestureRecognizer {
  public:
    /** @brief Process a contact transition or movement.
     * @param event Contact event in logical window coordinates.
     * @return Relative gesture, zero for baseline changes or ignored input.
     */
    GestureDelta update(const PointerEvent& event) {
        if (event.phase == PointerPhase::cancel) {
            reset();
            return {};
        }
        if (event.phase == PointerPhase::up) {
            contacts_.erase(event.id);
            return {};
        }
        if (!std::isfinite(event.x) || !std::isfinite(event.y))
            return {};
        if (event.phase == PointerPhase::down) {
            contacts_.try_emplace(event.id, Point{event.x, event.y});
            return {};
        }
        auto it = contacts_.find(event.id);
        if (it == contacts_.end())
            return {};
        const auto before = sample();
        it->second = {event.x, event.y};
        const auto after = sample();
        if (contacts_.size() > 3)
            return {};
        GestureDelta result;
        if (contacts_.size() == 3) {
            result.pitch = (before.y - after.y) * std::numbers::pi / 360;
            return result;
        }
        result.right = before.x - after.x;
        result.up = after.y - before.y;
        if (contacts_.size() == 2 && before.distance >= 1 && after.distance >= 1) {
            result.zoom = std::log2(after.distance / before.distance);
            result.rotation = std::remainder(after.angle - before.angle, 2 * std::numbers::pi);
        }
        return result;
    }

    /// Clear all tracked contacts.
    void reset() noexcept { contacts_.clear(); }
    /** @brief Inspect active contacts. @return Number of tracked contacts. */
    [[nodiscard]] std::size_t contact_count() const noexcept { return contacts_.size(); }

  private:
    /// Tracked contact position in input coordinates.
    struct Point {
        double x;
        double y;
    };
    /// Gesture geometry sampled from the current active contacts.
    struct Sample {
        double x;
        double y;
        double distance;
        double angle;
    };
    std::map<std::int64_t, Point> contacts_;

    Sample sample() const {
        const auto first = contacts_.begin()->second;
        if (contacts_.size() == 3) {
            double x = 0, y = 0;
            for (const auto& entry : contacts_) {
                x += entry.second.x / 3;
                y += entry.second.y / 3;
            }
            return {x, y, 0, 0};
        }
        if (contacts_.size() != 2)
            return {first.x, first.y, 0, 0};
        const auto second = std::next(contacts_.begin())->second;
        const double dx = second.x - first.x;
        const double dy = second.y - first.y;
        return {(first.x + second.x) / 2, (first.y + second.y) / 2, std::hypot(dx, dy),
                std::atan2(dy, dx)};
    }
};

} // namespace earthforge
