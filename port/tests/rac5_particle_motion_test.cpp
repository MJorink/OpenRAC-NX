// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which particle of Size Matters' last picture a particle of the new one is
// (game/rac5-ntsc/host/particle_motion.h).

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "game/rac5-ntsc/host/particle_motion.h"
#include "tests/check.h"

namespace {

using openrac::game::rac5::ParticleMotion;

// Two effects, and the colour of most particles here.
constexpr std::uint64_t kSparks = 1;
constexpr std::uint64_t kSmoke = 2;
constexpr std::uint32_t kGrey = 0x80808080u;

// A square's four corners, three numbers each.
using Square = std::array<float, 12>;

// A square around `x`, `y`, half of `size` to each side, turned by `angle`.
Square square(float x, float y, float size = 0.2f, float angle = 0.0f) {
    Square out{};

    for (std::size_t n = 0; n < 4; ++n) {
        const float across = (n & 1) != 0 ? size / 2 : -size / 2;
        const float down = (n & 2) != 0 ? size / 2 : -size / 2;

        out[n * 3] = x + across * std::cos(angle) - down * std::sin(angle);
        out[n * 3 + 1] = y + across * std::sin(angle) + down * std::cos(angle);
    }

    return out;
}

// Adds such squares, and says where each was.
void add(
    ParticleMotion& motion,
    const std::vector<Square>& squares,
    std::uint64_t effect = kSparks,
    std::uint32_t colour = kGrey
) {
    for (const Square& one : squares) {
        motion.add(effect, one, colour, 0.0f);
    }
}

// Whether particle `number` of the new picture comes from `from`.
bool comes_from(const ParticleMotion& motion, std::size_t number, const Square& from) {
    Square before{};

    if (!motion.corners_before(number, before)) {
        return false;
    }

    for (std::size_t n = 0; n < from.size(); ++n) {
        if (std::abs(before[n] - from[n]) > 1.0e-3f) {
            return false;
        }
    }

    return true;
}

// Whether particle `number` is new.
bool is_new(const ParticleMotion& motion, std::size_t number) {
    Square before{};

    return !motion.corners_before(number, before);
}

// One that is about where it was goes on from there; one far from all others is new, as is the same
// thing in another effect.
void test_a_particle_goes_on_from_its_place() {
    ParticleMotion motion;

    add(motion, {square(0.0f, 0.0f), square(5.0f, 0.0f)});
    motion.follow();
    CHECK(is_new(motion, 0));
    motion.begin_picture();
    add(motion, {square(5.05f, 0.0f), square(0.0f, 0.05f), square(9.0f, 9.0f)});
    add(motion, {square(0.0f, 0.05f)}, kSmoke);
    motion.follow();
    CHECK(comes_from(motion, 0, square(5.0f, 0.0f)));
    CHECK(comes_from(motion, 1, square(0.0f, 0.0f)));
    CHECK(is_new(motion, 2));
    CHECK(is_new(motion, 3));
}

// One that gets faster is found where its last movement takes it, not at one of those that stand
// beside its way, which are nearer at the end.
void test_a_known_movement_goes_on() {
    const std::vector<Square> row{square(1.0f, 0.3f), square(1.6f, 0.3f), square(2.2f, 0.3f)};
    ParticleMotion motion;
    float at = 0.0f;
    float step = 0.06f;

    add(motion, {square(at, 0.0f)});
    add(motion, row);

    // Until it has gone past them, by nearly a unit at a time.
    while (at < 5.0f) {
        const float from = at;

        at += step;
        step *= 1.15f;
        motion.begin_picture();
        add(motion, row);
        add(motion, {square(at, 0.0f)});
        motion.follow();
        CHECK(comes_from(motion, 0, row[0]) && comes_from(motion, 2, row[2]));
        CHECK(comes_from(motion, 3, square(from, 0.0f)));
    }

    CHECK(step > 0.7f);
}

// Particles that all move by the same long step are known by that; one that is gone from between
// them, and one that is new, do not confuse them.
void test_neighbours_move_together() {
    constexpr float kStep = 14.0f;
    ParticleMotion motion;
    std::vector<Square> first;
    std::vector<Square> second;

    for (int n = 0; n < 12; ++n) {
        const float x = static_cast<float>(n * n % 7) * 3.0f;
        const float y = static_cast<float>(n * 5 % 11) * 2.0f;

        first.push_back(square(x, y));

        // The sixth is gone.
        if (n != 5) {
            second.push_back(square(x + kStep, y));
        }
    }

    second.push_back(square(-50.0f, 0.0f));
    add(motion, first);
    motion.begin_picture();
    add(motion, second);
    motion.follow();

    for (std::size_t n = 0; n < 11; ++n) {
        CHECK(comes_from(motion, n, first[n < 5 ? n : n + 1]));
    }

    CHECK(is_new(motion, 11));
}

// Of two that are as near, the one with the same colour is taken.
void test_the_colour_tells_two_apart() {
    constexpr std::uint32_t kRed = 0x802020C0u;
    ParticleMotion motion;

    add(motion, {square(-0.05f, 0.0f)});
    add(motion, {square(0.05f, 0.0f)}, kSparks, kRed);
    motion.begin_picture();
    add(motion, {square(0.0f, 0.0f)}, kSparks, kRed);
    add(motion, {square(0.0f, 0.01f)});
    motion.follow();
    CHECK(comes_from(motion, 0, square(0.05f, 0.0f)));
    CHECK(comes_from(motion, 1, square(-0.05f, 0.0f)));
}

// One that grows comes from its smaller corners. One that is turned to another angle, as flames are
// in every picture, comes from the same place with the shape it has now.
void test_a_turned_particle_keeps_its_shape() {
    ParticleMotion motion;

    add(motion, {square(0.0f, 0.0f), square(5.0f, 0.0f)});
    motion.begin_picture();
    add(motion, {square(0.05f, 0.0f, 0.24f), square(5.05f, 0.0f, 0.2f, 2.5f)});
    motion.follow();
    CHECK(comes_from(motion, 0, square(0.0f, 0.0f)));
    CHECK(comes_from(motion, 1, square(5.0f, 0.0f, 0.2f, 2.5f)));
}

// Only the picture right before counts, and one that is started again counts once.
void test_only_the_last_picture_counts() {
    ParticleMotion motion;

    add(motion, {square(0.0f, 0.0f)});
    motion.begin_picture();
    add(motion, {square(0.02f, 0.0f)});
    motion.follow();
    motion.begin_again();
    add(motion, {square(0.03f, 0.0f)});
    motion.follow();
    CHECK(comes_from(motion, 0, square(0.0f, 0.0f)));
    motion.begin_picture();
    motion.begin_picture();
    add(motion, {square(0.03f, 0.0f)});
    motion.follow();
    CHECK(is_new(motion, 0));
    motion.begin_picture();
    motion.forget();
    add(motion, {square(0.03f, 0.0f)});
    motion.follow();
    CHECK(is_new(motion, 0));
}

}  // namespace

int main() {
    test_a_particle_goes_on_from_its_place();
    test_a_known_movement_goes_on();
    test_neighbours_move_together();
    test_the_colour_tells_two_apart();
    test_a_turned_particle_keeps_its_shape();
    test_only_the_last_picture_counts();

    return openrac::test::result();
}
