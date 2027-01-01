// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Strips that follow a free camera (frontend/camera_strips.cpp): laid again for another place, left
// alone where they were laid for, drawn at no size from where none is seen.
#include <cstdint>
#include <vector>

#include "game/common/frontend/camera_strips.h"
#include "tests/check.h"

namespace {

using openrac::renderer::EffectStrip;
using openrac::renderer::EffectVertex;
using openrac::renderer::Vec3;

constexpr Vec3 kForward{1, 0, 0};

// Numbers the vertices of two strips from the eye's x plus the data's; none from below 0.
int lay(
    const void* data, const float eye[3], const float forward[3], openrac_frame_strip_vertex* to
) {
    (void)forward;

    for (int n = 0; n < 7; ++n) {
        to[n] =
            {{eye[0] + *static_cast<const float*>(data) + static_cast<float>(n), 0, 0},
             {0.5f, 0.25f},
             static_cast<std::uint32_t>(n)};
    }

    return eye[2] >= 0.0f ? 1 : 0;
}

}  // namespace

int main() {
    float data = 100.0f;
    const openrac_frame_follow_desc desc{lay, &data, sizeof data, 7, {1, 0, 0}, {1, 0, 0}};
    const auto follow = openrac::frontend::camera_strips(desc);

    // The data is a copy.
    data = 0.0f;
    CHECK(follow != nullptr);
    CHECK(openrac::frontend::camera_strips({}) == nullptr);

    // Another's strip lies between the two that follow.
    std::vector<EffectStrip> strips(3);
    strips[0].count = 3;
    strips[1].first = 3;
    strips[1].count = 3;
    strips[2].first = 6;
    strips[2].count = 4;
    strips[0].follow = strips[2].follow = follow;

    std::vector<EffectVertex> vertices(10);
    vertices[4].x = 9.0f;

    // Where they were laid for: as recorded.
    CHECK(!openrac::frontend::lay_camera_strips(strips, vertices, {1, 0, 0}, kForward));
    CHECK(vertices[0].x == 0.0f);

    CHECK(openrac::frontend::lay_camera_strips(strips, vertices, {5, 0, 0}, kForward));
    CHECK(vertices[0].x == 105.0f && vertices[2].x == 107.0f && vertices[4].x == 9.0f);
    CHECK(vertices[6].x == 108.0f && vertices[9].x == 111.0f && vertices[9].rgba == 6);
    CHECK(vertices[9].s == 0.5f && vertices[9].t == 0.25f);

    // From where none is seen: no size.
    CHECK(openrac::frontend::lay_camera_strips(strips, vertices, {5, 0, -1}, kForward));
    CHECK(vertices[6].x == vertices[9].x && vertices[0].x == vertices[2].x);

    // With one of them missing the others stay.
    vertices[0].x = 7.0f;
    strips.pop_back();
    CHECK(!openrac::frontend::lay_camera_strips(strips, vertices, {5, 0, 0}, kForward));
    CHECK(vertices[0].x == 7.0f);

    return openrac::test::result();
}
