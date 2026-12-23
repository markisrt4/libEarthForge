// SPDX-License-Identifier: MIT
#pragma once
#include "earthforge/input/gesture_recognizer.hpp"
#include <memory>
#include <vector>

namespace earthforge {
/// Owner-thread X11 contact source. Uses a private display connection.
class XInput2TouchSource {
  public:
    /** @brief Open a private X11 connection and select touch events.
     * @param window Native X11 window identifier.
     * @throws std::runtime_error Connection or event selection failure.
     */
    explicit XInput2TouchSource(unsigned long window);
    ~XInput2TouchSource();
    XInput2TouchSource(const XInput2TouchSource&) = delete;
    XInput2TouchSource& operator=(const XInput2TouchSource&) = delete;
    /** @brief Drain at most 256 queued X events without waiting for input.
     * @return Translated contact events in queue order.
     */
    [[nodiscard]] std::vector<PointerEvent> poll();

  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace earthforge
