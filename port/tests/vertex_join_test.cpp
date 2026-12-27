// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// join_equal_vertices: only byte-identical vertices are joined, to the lowest, and every triangle keeps its
// place and its vertices' contents.
#include "scene/vertex_join.h"

#include <cstring>
#include <vector>

#include "check.h"
#include "scene/level.h"

using openrac::scene::join_equal_vertices;
using openrac::scene::Vertex;

int main() {
    std::vector<Vertex> v(6);
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::memset(&v[i], 0, sizeof(Vertex));
        v[i].position[0] = static_cast<float>(i);
    }
    v[4] = v[1];
    v[5] = v[1];
    v[5].light_slot = 3.0f;  // another light: not the same vertex
    v[3] = v[0];
    v[3].position[1] = -0.0f;  // equal as a number, not in its bytes

    std::vector<std::uint32_t> indices{0, 1, 2, 4, 2, 3, 5, 4, 0, 9, 4, 4};
    const std::vector<std::uint32_t> before = indices;
    CHECK(join_equal_vertices(v, indices) == 4);
    CHECK((indices == std::vector<std::uint32_t>{0, 1, 2, 1, 2, 3, 5, 1, 0, 9, 1, 1}));  // 9: past the vertices
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (before[i] < v.size()) {
            CHECK(std::memcmp(&v[before[i]], &v[indices[i]], sizeof(Vertex)) == 0);
        }
    }
    CHECK(join_equal_vertices(v, indices) == 0);
    std::vector<std::uint32_t> none;
    CHECK(join_equal_vertices(v, none) == 0);
    return openrac::test::result();
}
