// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// exact_half and pack_vertices: every value the disc's vertices can hold survives, and one that
// would not leaves the vertices unpacked.
#include "scene/packed_vertex.h"

#include <cmath>
#include <limits>
#include <vector>

#include "check.h"
#include "scene/level.h"

using namespace openrac::scene;

namespace {

float value(std::uint16_t half) {
    const int exponent = half >> 10 & 31;
    const float size = exponent == 0 ? 0.0f : std::ldexp(1.0f + static_cast<float>(half & 1023) / 1024.0f, exponent - 15);
    return (half & 0x8000) != 0 ? -size : size;
}

bool kept(float f) {
    std::uint16_t half = 0;
    return exact_half(f, half) && value(half) == f && std::signbit(value(half)) == std::signbit(f);
}

}  // namespace

int main() {
    for (int i = 0; i <= 256; ++i) {
        CHECK(kept(static_cast<float>(i) / 128.0f));
        CHECK(kept(static_cast<float>(i) / 256.0f));
    }
    for (int i = -2; i < 64; ++i) {
        CHECK(kept(static_cast<float>(i)));
    }
    CHECK(kept(-0.0f));
    CHECK(kept(65504.0f));
    CHECK(kept(0x1p-14f));
    std::uint16_t half = 0;
    for (const float f : {0.1f, 1.0f / 255.0f, 65536.0f, 2049.0f, 0x1p-15f, std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::quiet_NaN()}) {
        CHECK(!exact_half(f, half));
    }

    std::vector<Vertex> v(2);
    v[1] = {{1, 2, 3}, {0.1f, 0.2f, 0.3f}, {0.7f, -0.9f}, {0.5f, 1.0f, 1.9921875f, 1.0f}, {1, 2, 3, 4},
            {0.25f, 0.75f, 0.0f, 0.0f}, 63.0f};
    const PackedVertices packed = pack_vertices(v);
    CHECK(packed.surface.size() == 2 && packed.skin.size() == 2);
    if (packed.surface.size() == 2 && packed.skin.size() == 2) {
        for (int k = 0; k < 4; ++k) {
            CHECK(value(packed.surface[1].colour[k]) == v[1].colour[k]);
            CHECK(value(packed.skin[1].weights[k]) == v[1].weights[k]);
            CHECK(packed.skin[1].joints[k] == v[1].joints[k]);
        }
        for (int k = 0; k < 3; ++k) {
            CHECK(packed.skin[1].normal[k] == v[1].normal[k]);
        }
        CHECK(packed.surface[1].uv[0] == v[1].uv[0] && packed.surface[1].uv[1] == v[1].uv[1]);
        CHECK(value(packed.surface[1].light_slot) == 63.0f);
    }
    v[0].colour[2] = 0.1f;
    CHECK(pack_vertices(v).surface.empty() && pack_vertices(v).skin.empty());
    CHECK(pack_vertices({}).surface.empty());
    return openrac::test::result();
}
