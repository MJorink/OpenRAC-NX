// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What a frame between two of the game's pictures shows of the strips
// (game/common/frontend/picture_motion.h).

#include <vector>

#include "game/common/frontend/picture_motion.h"
#include "tests/check.h"

namespace {

using openrac::frontend::move_vertices;
using openrac::frontend::slide_picture;
using openrac::renderer::EffectVertex;
using openrac::renderer::Vec3;

// The vertices move in a line, and nothing else of them changes.
void test_vertices_move_in_a_line() {
    std::vector<EffectVertex> vertices{
        {4.0f, 2.0f, 0.0f, 0.5f, 0.25f, 0x80402010u}, {1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0x80808080u}
    };
    const std::vector<Vec3> before{{0.0f, 2.0f, 8.0f}, {1.0f, 1.0f, 1.0f}};

    move_vertices(vertices, before, 0.25f);
    CHECK(vertices[0].x == 1.0f && vertices[0].y == 2.0f && vertices[0].z == 6.0f);
    CHECK(vertices[0].s == 0.5f && vertices[0].t == 0.25f && vertices[0].rgba == 0x80402010u);
    CHECK(vertices[1].x == 1.0f && vertices[1].y == 1.0f && vertices[1].z == 1.0f);
}

// A projected picture moves over the vertices, which stay.
void test_a_picture_moves_over_its_strip() {
    std::vector<EffectVertex> vertices{{4.0f, 2.0f, 0.0f, 0.5f, 0.25f, 0x80402010u, 2.0f}};
    const std::vector<Vec3> before{{0.25f, 0.25f, 1.0f}};

    slide_picture(vertices, before, 0.5f);
    CHECK(vertices[0].s == 0.375f && vertices[0].t == 0.25f && vertices[0].q == 1.5f);
    CHECK(vertices[0].x == 4.0f && vertices[0].y == 2.0f && vertices[0].z == 0.0f);
    CHECK(vertices[0].rgba == 0x80402010u);
}

}  // namespace

int main() {
    test_vertices_move_in_a_line();
    test_a_picture_moves_over_its_strip();

    return openrac::test::result();
}
