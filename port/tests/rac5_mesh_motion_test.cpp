// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which mesh of Size Matters' last picture a mesh of the new one is, and so where its vertices move
// from (game/rac5-ntsc/host/mesh_motion.h).

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "game/rac5-ntsc/host/mesh_motion.h"
#include "tests/check.h"

namespace {

using openrac::game::rac5::MeshMotion;

// Two meshes' data.
constexpr std::uint64_t kCrate = 0x1000;
constexpr std::uint64_t kHero = 0x2000;

// The places of a mesh of three vertices that stands at `x`.
std::vector<float> triangle(float x) {
    return {x, 0.0f, 0.0f, x + 1.0f, 0.0f, 0.0f, x, 1.0f, 0.0f};
}

// Draws such a mesh and returns the places that it moves from.
std::span<const float> draw(MeshMotion& motion, std::uint64_t mesh, float x) {
    return motion.follow(mesh, {x, 0.0f, 0.0f}, triangle(x));
}

// Whether `places` are those of the mesh at `x`.
bool stands_at(std::span<const float> places, float x) {
    return std::ranges::equal(places, triangle(x));
}

// A mesh moves from where its own data was drawn, and one new in the picture from nowhere.
void test_a_mesh_moves_from_its_last_place() {
    MeshMotion motion;

    CHECK(draw(motion, kHero, 0.0f).empty());
    motion.begin_picture();
    CHECK(stands_at(draw(motion, kHero, 0.5f), 0.0f));
    CHECK(draw(motion, kCrate, 0.5f).empty());
    motion.begin_picture();
    CHECK(stands_at(draw(motion, kHero, 0.9f), 0.5f));
}

// Of copies of one mesh each moves from the nearest, and no two from the same one.
void test_copies_are_told_apart_by_place() {
    MeshMotion motion;

    (void)draw(motion, kCrate, 0.0f);
    (void)draw(motion, kCrate, 2.0f);
    (void)draw(motion, kCrate, 3.0f);
    motion.begin_picture();
    // Drawn in another order, and one that is new beside them.
    CHECK(stands_at(draw(motion, kCrate, 3.1f), 3.0f));
    CHECK(stands_at(draw(motion, kCrate, 0.1f), 0.0f));
    CHECK(stands_at(draw(motion, kCrate, 2.1f), 2.0f));
    CHECK(draw(motion, kCrate, 2.2f).empty());
}

// One that is suddenly far away, or has another shape, is not the same thing moving.
void test_a_jump_or_another_shape_moves_from_nowhere() {
    MeshMotion motion;

    (void)draw(motion, kHero, 0.0f);
    motion.begin_picture();
    CHECK(draw(motion, kHero, MeshMotion::kFarthestStep + 0.1f).empty());

    constexpr std::array kFourth{0.0f, 0.0f, 0.0f};
    std::vector<float> longer = triangle(0.0f);

    longer.insert(longer.end(), kFourth.begin(), kFourth.end());
    CHECK(motion.follow(kHero, {0.0f, 0.0f, 0.0f}, longer).empty());
}

// A picture that the game leaves unfinished changes nothing for the one drawn in its place.
void test_an_unfinished_picture_does_not_count() {
    MeshMotion motion;

    (void)draw(motion, kHero, 0.0f);
    motion.begin_picture();
    CHECK(stands_at(draw(motion, kHero, 0.2f), 0.0f));
    motion.begin_again();
    CHECK(stands_at(draw(motion, kHero, 0.3f), 0.0f));
    motion.begin_picture();
    CHECK(stands_at(draw(motion, kHero, 0.6f), 0.3f));
}

// Two pictures on, or after the level is left, nothing goes on.
void test_only_the_last_picture_counts() {
    MeshMotion motion;

    (void)draw(motion, kHero, 0.0f);
    motion.begin_picture();
    motion.begin_picture();
    CHECK(draw(motion, kHero, 0.0f).empty());
    motion.forget();
    CHECK(draw(motion, kHero, 0.0f).empty());
}

}  // namespace

int main() {
    test_a_mesh_moves_from_its_last_place();
    test_copies_are_told_apart_by_place();
    test_a_jump_or_another_shape_moves_from_nowhere();
    test_an_unfinished_picture_does_not_count();
    test_only_the_last_picture_counts();

    return openrac::test::result();
}
