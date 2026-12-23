// SPDX-License-Identifier: MIT
#include "earthforge/input/gesture_recognizer.hpp"
#include <gtest/gtest.h>
#include <limits>

TEST(GestureRecognizer, TracksPointerSequence) {
    using namespace earthforge;
    GestureRecognizer input;
    using P = PointerPhase;
    auto send = [&](int id, P phase, double x, double y) {
        return input.update({id, phase, x, y});
    };
    auto zero = [](GestureDelta d) {
        EXPECT_TRUE(d.right == 0 && d.up == 0 && d.zoom == 0 && d.rotation == 0 && d.pitch == 0);
    };
    zero(send(1, P::move, 5, 5));
    zero(send(1, P::down, 0, 0));
    auto d = send(1, P::move, 4, 3);
    EXPECT_TRUE(d.right == -4 && d.up == 3 && d.zoom == 0);
    zero(send(2, P::down, 14, 3));
    d = send(2, P::move, 24, 3);
    EXPECT_TRUE(d.zoom == 1 && d.right == -5 && d.rotation == 0);
    d = send(2, P::move, 4, 23);
    EXPECT_TRUE(std::abs(d.rotation - std::numbers::pi / 2) < 1e-12);
    EXPECT_TRUE(std::abs(d.zoom) < 1e-12);
    zero(send(3, P::down, 100, 100));
    d = send(3, P::move, 200, 70);
    EXPECT_TRUE(std::abs(d.pitch - std::numbers::pi / 36) < 1e-12);
    EXPECT_TRUE(d.right == 0 && d.up == 0 && d.zoom == 0 && d.rotation == 0);
    zero(send(4, P::down, 0, 0));
    zero(send(4, P::move, 10, 20));
    zero(send(4, P::up, 0, 0));
    d = send(3, P::move, 210, 100);
    EXPECT_TRUE(std::abs(d.pitch + std::numbers::pi / 36) < 1e-12);
    zero(send(3, P::up, 0, 0));
    zero(send(2, P::up, 0, 0));
    d = send(1, P::move, 5, 4);
    EXPECT_TRUE(d.right == -1 && d.up == 1 && d.zoom == 0);
    zero(send(1, P::move, std::numeric_limits<double>::quiet_NaN(), 0));
    zero(send(1, P::cancel, 0, 0));
    EXPECT_TRUE(input.contact_count() == 0);
    zero(send(1, P::move, 50, 50));
    zero(send(1, P::down, 0, 0));
    zero(send(2, P::down, 0, 0));
    d = send(2, P::move, 1, 0);
    EXPECT_TRUE(d.zoom == 0 && d.rotation == 0);
    input.reset();
    EXPECT_TRUE(input.contact_count() == 0);
}
