// SPDX-License-Identifier: MIT
#pragma once
#include "earthforge/input/gesture_recognizer.hpp"
#include <memory>
#include <vector>

namespace earthforge {
/// Owner-thread X11 contact source. Uses a private display connection.
class XInput2TouchSource {
  public:
    explicit XInput2TouchSource(unsigned long window);
    ~XInput2TouchSource();
    XInput2TouchSource(const XInput2TouchSource&) = delete;
    XInput2TouchSource& operator=(const XInput2TouchSource&) = delete;
    /// Drain at most 256 queued X events without waiting for input.
    [[nodiscard]] std::vector<PointerEvent> poll();

  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace earthforge
