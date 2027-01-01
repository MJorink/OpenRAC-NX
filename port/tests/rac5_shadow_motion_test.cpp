// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How Size Matters' shadows were cast in the last picture (game/rac5-ntsc/host/shadow_motion.h).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "game/rac5-ntsc/host/shadow_motion.h"
#include "tests/check.h"

namespace {

using openrac::game::rac5::ShadowMotion;
using Matrix = ShadowMotion::Matrix;

// Two views, and a shadow's image, which has another number in every picture.
constexpr std::uint64_t kView = 1;
constexpr std::uint64_t kOtherView = 2;
constexpr std::uint32_t kImage = 40;
constexpr Matrix kUnit{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

// What casts the shadow of a body at `x` on what is in the world's coordinates: S goes with x, T
// with z, and Q is the way down.
Matrix cast_from(float x) {
    return {{{0.5f, 0, 0, 0}, {0, 0, -1.0f, 0}, {0, 0.5f, 0, 0}, {-0.5f * x, 0, 3.0f, 1}}};
}

// The same for a mesh that `world` turns a quarter, makes twice as large, and puts at 7, 0, 2.
constexpr Matrix kWorld{{{0, 0, -2, 0}, {0, 2, 0, 0}, {2, 0, 0, 0}, {7, 0, 2, 1}}};

Matrix on_mesh(const Matrix& cast) {
    Matrix out{};

    for (std::size_t c = 0; c < 4; ++c) {
        for (std::size_t r = 0; r < 4; ++r) {
            for (std::size_t n = 0; n < 4; ++n) {
                out[c][r] += cast[n][r] * kWorld[c][n];
            }
        }
    }

    return out;
}

bool same(const Matrix& a, const Matrix& b) {
    for (std::size_t c = 0; c < 4; ++c) {
        for (std::size_t r = 0; r < 4; ++r) {
            if (std::abs(a[c][r] - b[c][r]) > 1.0e-5f) {
                return false;
            }
        }
    }

    return true;
}

// Whether `cast` goes from a body at `before` to one at `now`.
bool goes(const std::optional<ShadowMotion::Cast>& cast, float before, float now) {
    return cast && same(cast->before, cast_from(before)) && same(cast->now, cast_from(now));
}

// A shadow moves from its last place, whichever mesh it falls on first.
void test_a_shadow_moves_from_its_last_place() {
    ShadowMotion motion;

    CHECK(!motion.follow(kImage, kView, cast_from(0.0f), kUnit));
    motion.begin_picture();
    CHECK(goes(motion.follow(kImage + 1, kView, on_mesh(cast_from(0.5f)), kWorld), 0.0f, 0.5f));
    CHECK(goes(motion.follow(kImage + 1, kView, cast_from(0.5f), kUnit), 0.0f, 0.5f));
    CHECK(!motion.follow(kImage + 1, kOtherView, cast_from(0.5f), kUnit));
    motion.begin_picture();
    CHECK(goes(motion.follow(kImage, kView, cast_from(0.9f), kUnit), 0.5f, 0.9f));
}

// Two bodies' shadows do not change places, whichever is drawn first.
void test_two_shadows() {
    ShadowMotion motion;

    (void)motion.follow(kImage, kView, cast_from(0.0f), kUnit);
    (void)motion.follow(kImage + 1, kView, cast_from(3.0f), kUnit);
    motion.begin_picture();
    CHECK(goes(motion.follow(kImage, kView, cast_from(3.2f), kUnit), 3.0f, 3.2f));
    CHECK(goes(motion.follow(kImage + 1, kView, cast_from(0.2f), kUnit), 0.0f, 0.2f));
    // There is none left for a third.
    CHECK(!motion.follow(kImage + 2, kView, cast_from(0.2f), kUnit));
}

// A body that is put elsewhere has no way between, nor has one after the pictures are forgotten. A
// picture that is started again counts once.
void test_what_does_not_move() {
    ShadowMotion motion;

    (void)motion.follow(kImage, kView, cast_from(0.0f), kUnit);
    motion.begin_picture();
    (void)motion.follow(kImage, kView, cast_from(0.1f), kUnit);
    motion.begin_again();
    CHECK(goes(motion.follow(kImage, kView, cast_from(0.2f), kUnit), 0.0f, 0.2f));
    motion.begin_picture();
    CHECK(!motion.follow(kImage, kView, cast_from(50.0f), kUnit));
    motion.begin_picture();
    motion.forget();
    CHECK(!motion.follow(kImage, kView, cast_from(50.0f), kUnit));
    // A mesh without any size has no place for one.
    CHECK(!motion.follow(kImage + 1, kView, kUnit, Matrix{}));
}

}  // namespace

int main() {
    test_a_shadow_moves_from_its_last_place();
    test_two_shadows();
    test_what_does_not_move();

    return openrac::test::result();
}
