// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Checks clip_strip_triangle (polaris/features/effects/strip_clip.h) against the rules of rac1's strip
// program: drawn whole, dropped, or cut at the planes, with the colour cut to whole numbers. Also
// checks clip_quad_near, the port's near cut of effect quads, and clip_strip_near, that of strips.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "check.h"
#include "game/common/frontend/geometry.h"
#include "polaris/features/effects/strip_clip.h"

namespace {

using openrac::renderer::clip_quad_near;
using openrac::renderer::clip_strip_near;
using openrac::renderer::clip_strip_triangle;
using openrac::renderer::EffectVertex;

// x, y and z as they are, w always 1: the planes sit at +-1.
constexpr std::array<float, 16> kClip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// Returns a vertex at (`x`, `y`, `z`) with no texture coordinates and the colour `rgba`.
EffectVertex at(float x, float y, float z, std::uint32_t rgba = 0x80808080) {
    return {x, y, z, 0, 0, rgba};
}

// Returns what clip_strip_triangle makes of `triangle` against the planes at +-1.
std::vector<EffectVertex> cut(const std::array<EffectVertex, 3>& triangle) {
    std::vector<EffectVertex> out;

    clip_strip_triangle(kClip, triangle, out);
    return out;
}

// Returns what clip_quad_near adds for `quad` (near plane at z = 1), or nothing if it is not cut.
std::vector<EffectVertex> cut_quad(const std::array<EffectVertex, 4>& quad) {
    std::vector<EffectVertex> out;

    clip_quad_near(kClip, quad, out);
    return out;
}

// Whether every corner of `out` sits on or in front of the near plane z = 1.
bool in_front(const std::vector<EffectVertex>& out) {
    bool front = true;

    // Each corner against the plane, with room for float error.
    for (const EffectVertex& v : out) {
        front = front && v.z <= 1.0001f;
    }

    return front;
}

// The quad checks: whole, dropped to GL, or cut into one or two pieces.
void check_quads() {
    // All in front, or all behind: not cut.
    CHECK(cut_quad({at(0, 0, 0), at(1, 0, 0), at(0, 1, 0), at(1, 1, 0)}).empty());
    CHECK(cut_quad({at(0, 0, 3), at(1, 0, 3), at(0, 1, 3), at(1, 1, 3)}).empty());
    // The far side behind: one piece, its new corners a third of the way, the colour mixed in a
    // straight line (green 0x30 to 0 is 0x20, red 0 to 0x60 is 0x20).
    {
        const auto out = cut_quad(
            {at(0, 0, 0, 0x50003000),
             at(1, 0, 0, 0x50003000),
             at(0, 1, 3, 0x00000060),
             at(1, 1, 3, 0x00000060)}
        );
        CHECK(out.size() == 4);
        CHECK(in_front(out));
        CHECK(out.size() == 4 && (out[2].rgba & 0xFFFF) == 0x201F);
    }
    // One corner behind: five corners, two pieces. Three behind: three corners, one piece.
    {
        const auto five = cut_quad({at(0, 0, 0), at(1, 0, 0), at(0, 1, 0), at(1, 1, 3)});
        const auto three = cut_quad({at(0, 0, 0), at(1, 0, 3), at(0, 1, 3), at(1, 1, 3)});
        CHECK(five.size() == 8);
        CHECK(three.size() == 4);
        CHECK(in_front(five) && in_front(three));
    }
    // A twisted quad, two opposite corners behind (rac3's Marcadia: the cut read past its table and
    // stopped the game): each triangle cut on its own, one piece each.
    {
        const auto ends = cut_quad({at(0, 0, 3), at(1, 0, 0), at(0, 1, 0), at(1, 1, 3)});
        const auto middle = cut_quad({at(0, 0, 0), at(1, 0, 3), at(0, 1, 3), at(1, 1, 0)});
        CHECK(ends.size() == 8);
        CHECK(middle.size() == 8);
        CHECK(in_front(ends) && in_front(middle));
    }
    // A corner at NaN or infinity is dropped, not cut.
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        CHECK(cut_quad({at(nan, 0, 0), at(1, 0, 3), at(0, 1, 0), at(1, 1, 0)}).empty());
        CHECK(cut_quad({at(0, 0, inf), at(1, 0, 0), at(0, 1, 0), at(1, 1, 0)}).empty());
    }
}

// Checks that cutting off the last corner keeps both pieces in the original strip order.
void test_quad_piece_order() {
    // The last corner is twice as deep as the near plane, before the shader's small depth push.
    constexpr float kBehind = 2.0f;
    const auto pieces = cut_quad({at(0, 0, 0), at(1, 0, 0), at(0, 1, 0), at(1, 1, kBehind)});

    // The cut meets the right and top edges halfway, within the depth push.
    constexpr float kHalf = 0.5f;
    constexpr float kTolerance = 1.0e-6f;
    constexpr std::array kX{0.0f, 1.0f, 0.0f, 1.0f, 1.0f, kHalf, 0.0f, 0.0f};
    constexpr std::array kY{0.0f, 0.0f, 1.0f, kHalf, kHalf, 1.0f, 1.0f, 1.0f};

    CHECK(pieces.size() == kX.size());

    // The second piece shares the first cut point and repeats its last corner.
    for (std::size_t n = 0; n < std::min(pieces.size(), kX.size()); ++n) {
        CHECK(std::abs(pieces[n].x - kX[n]) < kTolerance);
        CHECK(std::abs(pieces[n].y - kY[n]) < kTolerance);
    }
}

// Checks the order of a dropped triangle, two cut fans and the untouched tail of a strip.
void test_strip_fan_order() {
    // Clip w is x, with both sides at the centre. The eye plane bisects each crossing.
    constexpr std::array<float, 16> kEye = {0, 0, 0, 1};
    constexpr float kFront = 2.0e-3f;
    constexpr std::size_t kHidden = 3;
    std::array<EffectVertex, 7> strip{};  // Three behind, four ahead.

    // The texture coordinate names the source corner, including across the cut.
    for (std::size_t n = 0; n < strip.size(); ++n) {
        // The first triangle lies behind the eye.
        strip[n] = at(n < kHidden ? 0.0f : kFront, 0, 0);
        strip[n].s = static_cast<float>(n);
    }

    std::vector<EffectVertex> out;

    CHECK(clip_strip_near(kEye, strip, out));

    // Halfway indices on edges 3-1, 2-3 and 4-2, then the two triangles wholly in front.
    constexpr std::array kOrder{
        2.0f, 2.5f, 3.0f, 3.0f, 2.5f, 3.0f, 3.0f, 3.0f, 4.0f, 3.0f, 4.0f, 5.0f, 4.0f, 5.0f, 6.0f
    };

    CHECK(out.size() == kOrder.size());

    // The fan must keep the corner order for blending.
    for (std::size_t n = 0; n < std::min(out.size(), kOrder.size()); ++n) {
        CHECK(out[n].s == kOrder[n]);
    }
}

// A strip that passes the camera: a floor 1 below an eye at 0 that looks along x, w the depth.
void check_strips_past_the_camera() {
    // Clip x is world y, clip y is world z and w is world x (column-major).
    constexpr std::array<float, 16> kEyeClip = {0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.1f, 0};
    std::vector<EffectVertex> out;

    // Wholly in front, or wholly behind: not cut.
    CHECK(!clip_strip_near(kEyeClip, std::array{at(1, 0, -1), at(1, 1, -1), at(2, 0, -1)}, out));
    CHECK(!clip_strip_near(kEyeClip, std::array{at(-1, 0, -1), at(-1, 1, -1), at(-2, 0, -1)}, out));
    CHECK(out.empty());

    // From 100 behind to 100 in front, 100 to either side, then on to 200 in front.
    const std::array floor{
        at(-100, -100, -1, 0x80000000),
        at(-100, 100, -1, 0x80000000),
        at(100, -100, -1, 0x80404040),
        at(100, 100, -1, 0x80404040),
        at(200, -100, -1, 0x80404040),
    };

    CHECK(clip_strip_near(kEyeClip, floor, out));
    CHECK(out.size() > 3 && out.size() % 3 == 0);

    float nearest = 100;

    // No corner behind, none far off the screen, and no colour outside the strip's.
    for (const EffectVertex& v : out) {
        nearest = std::min(nearest, v.x);
        CHECK(v.x > 0);
        CHECK(std::abs(v.y) <= 2.01f * v.x && std::abs(v.z) <= 2.01f * v.x);
        CHECK((v.rgba & 0xFF) <= 0x40 && (v.rgba & 0xFF) >= 0x1F);
    }

    // The floor still reaches past the bottom of the picture, half a unit in front of the eye.
    CHECK(std::abs(nearest - 0.5f) < 0.01f);
    // The triangle in front came as it was.
    CHECK(out.back().x == 200);

    out.clear();
    // A corner that is no number: its triangle is left out.
    CHECK(clip_strip_near(
        kEyeClip,
        std::array{at(-1, 0, -1), at(1, std::numeric_limits<float>::quiet_NaN(), -1), at(1, 0, -1)},
        out
    ));
    CHECK(out.empty());
}

// The strip program's matrix holds 3 times the game's 4:3 view each way, so the picture's side is at
// a third. A wide picture shows what is past it, once the matrix is opened (open_strip_cut).
void check_wide_picture() {
    constexpr float kSide = 1.0f / 3.0f;
    constexpr float kWide = 4.0f / 3.0f;  // a 16:9 picture over a 4:3 one

    // Between the sides of the two pictures, with one corner past the program's own plane.
    const std::array<EffectVertex, 3> beside{
        at(kSide * 1.1f, 0, 0), at(kSide * 1.2f, 0.1f, 0), at(2, 0, 0)
    };

    CHECK(cut(beside).empty());

    std::array<float, 16> opened = kClip;
    std::vector<EffectVertex> out;

    openrac::frontend::open_strip_cut(opened, kWide, 1.0f);
    clip_strip_triangle(opened, beside, out);
    CHECK(!out.empty());

    // Past the side of the wide picture too: still dropped.
    out.clear();
    clip_strip_triangle(opened, {at(0.5f, 0, 0), at(0.6f, 0.1f, 0), at(2, 0, 0)}, out);
    CHECK(out.empty());

    // Only the x terms are opened to the sides, and the y terms with the Field of View.
    CHECK(opened[0] == kClip[0] / kWide && opened[5] == kClip[5] && opened[15] == kClip[15]);
    openrac::frontend::open_strip_cut(opened, 1.0f, 2.0f);
    CHECK(opened[0] == kClip[0] / kWide && opened[5] == kClip[5] / 2.0f);

    // A 4:3 picture keeps the game's own cut.
    std::array<float, 16> same = kClip;

    openrac::frontend::open_strip_cut(same, 1.0f, 1.0f);
    CHECK(same == kClip);
}

// Checks that the cut interpolates a projected vertex's divisor.
void test_projection_at_the_cut() {
    // What a projected vertex is divided by is cut with it: halfway from 1 to 1.5 is 1.25.
    EffectVertex out_of_view = at(3, 0, 0);

    out_of_view.q = 1.5f;
    float most = 0.0f;

    // The new corners on the right edge have the largest divisor.
    for (const EffectVertex& v : cut({at(-1, 0, 0), out_of_view, at(-1, 1, 0)})) {
        most = std::max(most, v.q);
    }

    // Allow for rounding at the intersection.
    constexpr float kTolerance = 1.0e-5f;

    CHECK(std::abs(most - 1.25f) < kTolerance);
}

// Checks that a whole triangle keeps its input order.
void test_whole_triangle_order() {
    // Inside every plane: the triangle as it came.
    constexpr float kHalf = 0.5f;
    const auto out = cut({at(0, 0, 0), at(kHalf, 0, 0), at(0, kHalf, 0)});

    // The last two corners lie halfway to the right and top planes.
    constexpr std::size_t kCorners = 3;

    CHECK(out.size() == kCorners);
    CHECK(
        out.size() == kCorners && out.front().x == 0 && out[1].x == kHalf && out.back().y == kHalf
    );
}

}  // namespace

// Runs the clipping and wide picture checks.
int main() {
    check_quads();
    test_quad_piece_order();
    test_strip_fan_order();
    check_strips_past_the_camera();
    check_wide_picture();
    test_projection_at_the_cut();
    test_whole_triangle_order();

    // All three past x = w: dropped.
    CHECK(cut({at(2, 0, 0), at(3, 0, 0), at(2, 1, 0)}).empty());
    // All three past y = -w once taken 3 times, though inside the plane itself: dropped.
    CHECK(cut({at(0, -0.5f, 0), at(0.2f, -0.6f, 0), at(5, -0.5f, 0)}).empty());
    // Past the far plane only: not cut.
    CHECK(cut({at(0, 0, 2), at(0.5f, 0, 2), at(0, 0.5f, 2)}).size() == 3);
    // One vertex past x = w: cut into a fan of two triangles, every vertex on or inside the plane.
    {
        const auto out = cut({at(0, 0, 0), at(2, 0, 0, 0x80FF0000), at(0, 0.5f, 0)});
        CHECK(out.size() == 6);
        bool inside = true;

        // Every vertex of the fan has to sit on or inside x = w.
        for (const EffectVertex& v : out) {
            inside = inside && v.x <= 1.0001f;
        }

        CHECK(inside);
        // The cut on the edge from (0,0) to (2,0) is halfway: 0x80 mixed with 0xFF is 191.5,
        // cut to 191 (0xBF).
        bool half = false;

        // One vertex of the fan has to carry the halfway colour.
        for (const EffectVertex& v : out) {
            half = half
                   || (v.x > 0.999f && v.y == 0.0f && (v.rgba & 0xFF) == 0x40
                       && ((v.rgba >> 16) & 0xFF) == 0xBF);
        }

        CHECK(half);
    }
    // One vertex past the near plane z = -w: cut there.
    {
        const auto out = cut({at(0, 0, -3), at(0.5f, 0, 0), at(0, 0.5f, 0)});
        CHECK(out.size() == 6);
        bool near = true;

        // Every vertex of the fan has to sit on or inside the near plane.
        for (const EffectVertex& v : out) {
            near = near && v.z >= -1.0001f;
        }

        CHECK(near);
    }

    return openrac::test::result();
}
