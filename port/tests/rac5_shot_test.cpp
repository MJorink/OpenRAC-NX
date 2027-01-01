// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which pictures of Size Matters begin another shot (game/rac5-ntsc/host/shot.h).

#include <cmath>

#include "game/rac5-ntsc/host/shot.h"
#include "tests/check.h"

namespace {

using openrac::game::rac5::Eye;
using openrac::game::rac5::eye_of;
using openrac::game::rac5::ShotWatch;

// Half a turn in degrees and in radians.
constexpr float kHalfTurn = 180.0f;
constexpr float kPi = 3.14159265f;

// An eye at `x`, turned by `degrees` around the vertical.
Eye eye(float x, float degrees) {
    const float angle = degrees * kPi / kHalfTurn;

    return {{x, 0.0f, 0.0f}, {std::cos(angle), 0.0f, std::sin(angle)}};
}

// A camera that follows, orbits, starts or stops goes on in one shot.
void test_a_moving_camera_does_not_cut() {
    ShotWatch watch;

    // The first camera of all has nothing before it.
    CHECK(watch.cut_to(eye(0.0f, 0.0f)));
    CHECK(!watch.cut_to(eye(0.4f, 5.0f)));
    CHECK(!watch.cut_to(eye(0.8f, 12.0f)));
    // Faster and faster behind a vehicle, then it stands.
    CHECK(!watch.cut_to(eye(1.9f, 12.0f)));
    CHECK(!watch.cut_to(eye(3.8f, 12.0f)));
    CHECK(!watch.cut_to(eye(6.0f, 12.0f)));
    CHECK(!watch.cut_to(eye(6.0f, 12.0f)));
}

// A jump, a sudden turn, or a small jump with a turn is another shot, and the next picture goes on
// from there.
void test_a_cut_is_found() {
    ShotWatch watch;

    (void)watch.cut_to(eye(0.0f, 0.0f));
    CHECK(watch.cut_to(eye(3.0f, 0.0f)));
    CHECK(!watch.cut_to(eye(3.1f, 0.0f)));
    CHECK(watch.cut_to(eye(3.1f, 40.0f)));
    CHECK(watch.cut_to(eye(3.7f, 55.0f)));
    CHECK(!watch.cut_to(eye(3.7f, 55.0f)));
}

// After a picture without a camera the next one is a new shot.
void test_a_forgotten_camera_is_new() {
    ShotWatch watch;

    (void)watch.cut_to(eye(0.0f, 0.0f));
    watch.forget();
    CHECK(watch.cut_to(eye(0.0f, 0.0f)));
}

// The place and the way out of a view matrix: a camera at (1, 2, 3) that looks along the first axis.
void test_the_eye_of_a_view() {
    const float view[4][4] = {{0, 0, -1, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}, {-3, -2, 1, 1}};
    const Eye found = eye_of(view);

    CHECK(found.place[0] == 1.0f && found.place[1] == 2.0f && found.place[2] == 3.0f);
    CHECK(found.forward[0] == 1.0f && found.forward[1] == 0.0f && found.forward[2] == 0.0f);
}

}  // namespace

int main() {
    test_a_moving_camera_does_not_cut();
    test_a_cut_is_found();
    test_a_forgotten_camera_is_new();
    test_the_eye_of_a_view();

    return openrac::test::result();
}
