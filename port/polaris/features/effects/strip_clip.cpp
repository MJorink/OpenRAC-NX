// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The strip program's triangle cut of strip_clip.h, plane by plane.

#include "polaris/features/effects/strip_clip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <vector>

namespace openrac::renderer {

namespace {

// effect.vert's depth push: z gains this times w before the GPU tests it (seen in effect.vert).
constexpr float kNearBias = 6.0e-7f;
// The plane number of the port's near plane, after the strip program's five.
constexpr int kPortNear = 5;
// The planes of a strip that passes the camera (clip_strip_near), after the port's near plane: just in
// front of the eye, then four sides.
constexpr int kEye = 6;
constexpr int kLastSide = 10;
// How far in front of the eye the first one lies: where effect.vert cuts a strip (near_cut 0).
constexpr float kEyeDepth = 1.0e-3f;
// Its sides, in half widths of the view: past the edges of the picture, so that no cut shows there.
constexpr float kSides = 2.0f;

// A vertex while it is cut: its place in clip space, its world position, STQ and colour.
struct ClipVertex {
    std::array<float, 4> p{};     // Its place in clip space: x, y, z, w.
    float x = 0, y = 0, z = 0;    // Its world position.
    float s = 0, t = 0, q = 1;    // Its texture coordinates.
    std::array<float, 4> rgba{};  // Its colour, one float per byte.
};

// CLIP's bits for one vertex: +x 1, -x 2, +y 4, -y 8, +z 16, -z 32, each against |w|.
unsigned clip_flags(const std::array<float, 4>& p, float scale) {
    const float w = std::fabs(p[3]);
    const float x = p[0] * scale;
    const float y = p[1] * scale;

    return (x > w ? 1u : 0u) | (x < -w ? 2u : 0u) | (y > w ? 4u : 0u) | (y < -w ? 8u : 0u)
           | (p[2] > w ? 16u : 0u) | (p[2] < -w ? 32u : 0u);
}

// Returns the vertex `k` of the way from `a` to `b`, every field mixed alike.
ClipVertex mix(const ClipVertex& a, const ClipVertex& b, float k) {
    ClipVertex v;

    // The clip-space place and the colour, one channel at a time.
    for (int i = 0; i < 4; ++i) {
        v.p[i] = a.p[i] + (b.p[i] - a.p[i]) * k;
        v.rgba[i] = a.rgba[i] + (b.rgba[i] - a.rgba[i]) * k;
    }

    v.x = a.x + (b.x - a.x) * k;
    v.y = a.y + (b.y - a.y) * k;
    v.z = a.z + (b.z - a.z) * k;
    v.s = a.s + (b.s - a.s) * k;
    v.t = a.t + (b.t - a.t) * k;
    v.q = a.q + (b.q - a.q) * k;

    return v;
}

// Returns the distance from the near plane after the depth push in effect.vert.
float near_distance(const std::array<float, 4>& position) {
    return position[3] - (position[2] + kNearBias * position[3]);
}

// Returns the distance to one plane, positive inside, using the program's numerator.
float inside(const ClipVertex& v, int plane) {
    // The planes in the order the program cuts them.
    switch (plane) {
        case 0:
            return v.p[3] + v.p[2];  // z = -w
        case 1:
            return v.p[3] + v.p[0];  // x = -w
        case 2:
            return v.p[3] - v.p[0];  // x = w
        case 3:
            return v.p[3] + v.p[1];  // y = -w
        case kPortNear:
            return near_distance(v.p);  // the GPU's test of effect.vert
        case kEye:
            return v.p[3] - kEyeDepth;  // w = kEyeDepth
        case kEye + 1:
            return kSides * v.p[3] + v.p[0];  // x = -2w
        case kEye + 2:
            return kSides * v.p[3] - v.p[0];  // x = 2w
        case kEye + 3:
            return kSides * v.p[3] + v.p[1];  // y = -2w
        case kLastSide:
            return kSides * v.p[3] - v.p[1];  // y = 2w
        default:
            return v.p[3] - v.p[1];  // y = w
    }
}

// Whether CLIP calls a vertex past one plane.
bool outside(const ClipVertex& v, int plane) {
    static constexpr std::array<unsigned, 5> kBit = {32, 2, 1, 8, 4};

    // The port's own planes are no CLIP bits.
    if (plane >= kPortNear) {
        return inside(v, plane) < 0.0f;
    }

    return (clip_flags(v.p, 1.0f) & kBit[static_cast<std::size_t>(plane)]) != 0;
}

// Cuts a polygon on one plane, edge by edge from the last vertex to the first.
// An edge leaving keeps its cut, one coming back the cut and its end.
std::vector<ClipVertex> cut(std::span<const ClipVertex> polygon, int plane) {
    std::vector<ClipVertex> out;

    // Cutting a convex polygon adds at most one corner. A twisted quad can still grow past it.
    out.reserve(polygon.size() + 1);

    // Each edge ends at polygon[i] and starts at the vertex before it, wrapping round.
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const ClipVertex& from = polygon[(i + polygon.size() - 1) % polygon.size()];
        const ClipVertex& to = polygon[i];
        const bool from_out = outside(from, plane);
        const bool to_out = outside(to, plane);

        // An edge wholly outside adds nothing.
        if (from_out && to_out) {
            continue;
        }

        // An edge that crosses the plane adds the point where it crosses.
        if (from_out || to_out) {
            const float a = inside(from, plane);
            const float b = inside(to, plane);

            out.push_back(mix(from, to, a / (a - b)));
        }

        // An end inside the plane is kept.
        if (!to_out) {
            out.push_back(to);
        }
    }

    return out;
}

// Returns `v` as a vertex to draw, its colour cut to whole bytes.
EffectVertex effect_vertex(const ClipVertex& v) {
    std::uint32_t rgba = 0;

    // One byte per channel, red in the lowest.
    for (int i = 0; i < 4; ++i) {
        // FTOI0 cuts towards zero; the bytes stay in 0..255.
        const float byte = std::fmin(std::fmax(v.rgba[i], 0.0f), 255.0f);

        rgba |= static_cast<std::uint32_t>(byte) << (8 * i);
    }

    return {v.x, v.y, v.z, v.s, v.t, rgba, v.q};
}

// Returns the clip position without unpacking attributes that only a crossing needs.
std::array<float, 4> clip_position(const Mat4& clip, const EffectVertex& vertex) {
    std::array<float, 4> position{};

    // The four columns contribute x, y, z and the translation, in that order.
    for (std::size_t row = 0; row < position.size(); ++row) {
        position[row] = clip[row] * vertex.x + clip[4 + row] * vertex.y + clip[8 + row] * vertex.z
                        + clip[12 + row];
    }

    return position;
}

// Unpacks the world position, colour and texture coordinates for the edge walk.
ClipVertex clip_vertex(const std::array<float, 4>& position, const EffectVertex& e) {
    ClipVertex v{position};

    // Each colour channel occupies eight bits, starting with red.
    for (std::size_t n = 0; n < v.rgba.size(); ++n) {
        v.rgba[n] = static_cast<float>((e.rgba >> (8 * n)) & 0xFFu);
    }

    v.x = e.x;
    v.y = e.y;
    v.z = e.z;
    v.s = e.s;
    v.t = e.t;
    v.q = e.q;

    return v;
}

// Projects a strip corner and unpacks its attributes for clipping.
ClipVertex clip_vertex(const Mat4& clip, const EffectVertex& vertex) {
    return clip_vertex(clip_position(clip, vertex), vertex);
}

// Adds `polygon` to `out` as a fan from its first corner; nothing for fewer than three.
void add_fan(const std::vector<ClipVertex>& polygon, std::vector<EffectVertex>& out) {
    // A triangle for each corner after the second.
    for (std::size_t i = 1; i + 1 < polygon.size(); ++i) {
        out.push_back(effect_vertex(polygon[0]));
        out.push_back(effect_vertex(polygon[i]));
        out.push_back(effect_vertex(polygon[i + 1]));
    }
}

// Cuts a crossing triangle on consecutive planes and appends the surviving fan to `out`.
void cut_planes(
    std::span<const ClipVertex> triangle, int first, int last, std::vector<EffectVertex>& out
) {
    std::vector<ClipVertex> polygon = cut(triangle, first);

    // The planes one by one, stopping once fewer than three corners are left.
    for (int plane = first + 1; plane <= last && polygon.size() >= 3; ++plane) {
        polygon = cut(polygon, plane);
    }

    // The GS draws the cut polygon as a fan from its first vertex.
    add_fan(polygon, out);
}

// Tests the fourth row of the view projection, which gives the depth at the eye.
bool behind_eye(const Mat4& clip, const EffectVertex& vertex) {
    return clip[3] * vertex.x + clip[7] * vertex.y + clip[11] * vertex.z + clip[15] < kEyeDepth;
}

// Checks that every coordinate in clip space is finite.
bool finite(const std::array<float, 4>& position) {
    // All four coordinates must be finite, including the two outside the depth test.
    return std::ranges::all_of(position, [](float c) { return std::isfinite(c); });
}

// Adds the two triangles of the strip `quad` to `out`, each cut at the near plane on its own, as
// pieces of four corners in strip order.
void cut_quad_triangles(const std::array<ClipVertex, 4>& quad, std::vector<EffectVertex>& out) {
    // The triangles 0 1 2 and 1 2 3.
    for (std::size_t first = 0; first < 2; ++first) {
        const std::vector<ClipVertex> part = cut(std::span(quad).subspan(first, 3), kPortNear);

        // A triangle wholly behind leaves nothing.
        if (part.size() < 3) {
            continue;
        }

        // A cut triangle has 3 corners (the last one twice) or 4.
        out.push_back(effect_vertex(part[0]));
        out.push_back(effect_vertex(part[1]));
        out.push_back(effect_vertex(part.size() > 3 ? part[3] : part[2]));
        out.push_back(effect_vertex(part[2]));
    }
}

}  // namespace

bool clip_quad_near(
    const std::array<float, 16>& clip,
    const std::array<EffectVertex, 4>& quad,
    std::vector<EffectVertex>& out
) {
    // Four clip coordinates for each corner of the quad.
    std::array<std::array<float, 4>, 4> positions{};
    std::size_t behind = 0;

    // Only a crossing needs an edge walk and a polygon.
    for (std::size_t n = 0; n < quad.size(); ++n) {
        positions[n] = clip_position(clip, quad[n]);

        // A corner at a NaN or infinite place (a teleport, an unset position) cannot be cut.
        // Drop the quad, as the GPU would draw garbage from it.
        if (!finite(positions[n])) {
            return true;
        }

        behind += near_distance(positions[n]) < 0.0f;
    }

    // All in front is drawn as it is; all behind is left for the GPU to drop.
    if (behind == 0 || behind == quad.size()) {
        return false;
    }

    std::array<ClipVertex, 4> corners{};

    // A crossing needs colour and texture coordinates at the cut.
    for (std::size_t n = 0; n < quad.size(); ++n) {
        corners[n] = clip_vertex(positions[n], quad[n]);
    }

    // The strip 0 1 2, 1 2 3 walks its edge as 0 1 3 2.
    const std::array polygon{corners[0], corners[1], corners[3], corners[2]};
    const std::vector<ClipVertex> cut_polygon = cut(polygon, kPortNear);

    const std::size_t n = cut_polygon.size();

    // A twisted quad (a strip across a jump, its edge walk crossing itself) can cut to 6 corners, no
    // single polygon in front, and a degenerate one to fewer than 3. Its two triangles are cut apart;
    // what is wholly behind is dropped.
    if (n < 3 || n > 5) {
        cut_quad_triangles(corners, out);

        return true;
    }

    // The cut polygon's corners as pieces of four, in strip order. A cut convex quad has 3 to 5
    // corners: 3 as one piece with its last corner twice, 4 as one, 5 as one and a triangle.
    static constexpr std::array<std::array<std::size_t, 8>, 3> kPieces{
        {{0, 1, 2, 2, 0, 0, 0, 0}, {0, 1, 3, 2, 0, 0, 0, 0}, {0, 1, 4, 2, 2, 3, 4, 4}}
    };
    const auto& order = kPieces[n - 3];

    // Each corner of the one or two pieces.
    for (std::size_t i = 0; i < (n == 5 ? 8u : 4u); ++i) {
        out.push_back(effect_vertex(cut_polygon[order[i]]));
    }

    return true;
}

void clip_strip_triangle(
    const std::array<float, 16>& clip,
    const std::array<EffectVertex, 3>& triangle,
    std::vector<EffectVertex>& out
) {
    // A triangle drawn whole or rejected needs no polygon storage on the heap.
    std::array<ClipVertex, 3> corners{};
    unsigned any = 0;
    unsigned all = ~0u;
    unsigned all_scaled = ~0u;

    // Each vertex into clip space, with its CLIP bits gathered for the whole triangle.
    for (std::size_t n = 0; n < triangle.size(); ++n) {
        corners[n] = clip_vertex(clip, triangle[n]);
        const ClipVertex& v = corners[n];
        const unsigned flags = clip_flags(v.p, 1.0f);

        any |= flags;
        all &= flags;
        all_scaled &= clip_flags(v.p, 3.0f);
    }

    constexpr unsigned kCut = 0x2F;  // every plane but z = w

    // No vertex past a cut plane: drawn whole.
    if ((any & kCut) == 0) {
        out.insert(out.end(), triangle.begin(), triangle.end());
        return;
    }

    // All past the same plane, or the same x or y plane at 3 times: wholly off, dropped.
    if ((all & kCut) != 0 || (all_scaled & 0x0F) != 0) {
        return;
    }

    // The strip program's five planes precede the port's near plane.
    cut_planes(corners, 0, kPortNear - 1, out);
}

bool strip_crosses_eye(const Mat4& clip, std::span<const EffectVertex> strip) {
    // At least two vertices are needed to cross the eye.
    if (strip.size() < 2) {
        return false;
    }

    const bool left = behind_eye(clip, strip.front());
    const auto rest = strip.subspan(1);

    // The first corner on the other side of the plane starts a cut.
    return std::ranges::any_of(rest, [&clip, left](const EffectVertex& vertex) {
        return behind_eye(clip, vertex) != left;
    });
}

bool clip_strip_near(
    const std::array<float, 16>& clip,
    std::span<const EffectVertex> strip,
    std::vector<EffectVertex>& out
) {
    // Wholly in front is drawn as it is; wholly behind is left for the GPU to drop.
    if (!strip_crosses_eye(clip, strip)) {
        return false;
    }

    // Two corners carry over from the last triangle. Only the new one needs a depth test.
    bool left = behind_eye(clip, strip.front());
    bool middle = behind_eye(clip, strip[1]);
    constexpr std::size_t kTriangle = 3;  // Corners per triangle

    // Triangle k is the strip's corners k, k + 1 and k + 2.
    for (std::size_t n = 0; n + kTriangle <= strip.size(); ++n) {
        const auto triangle = strip.subspan(n, kTriangle);
        const bool right = behind_eye(clip, triangle.back());
        const std::size_t past = static_cast<std::size_t>(left + middle + right);

        left = middle;
        middle = right;

        // Wholly in front.
        if (past == 0) {
            out.insert(out.end(), triangle.begin(), triangle.end());
            continue;
        }

        // Wholly behind.
        if (past == kTriangle) {
            continue;
        }

        const std::array polygon{
            clip_vertex(clip, triangle[0]),
            clip_vertex(clip, triangle[1]),
            clip_vertex(clip, triangle[2])
        };

        // A corner at a NaN or infinite place cannot be cut: the triangle is dropped, as a quad is.
        if (!std::ranges::all_of(polygon, finite, &ClipVertex::p)) {
            continue;
        }

        cut_planes(polygon, kEye, kLastSide, out);
    }

    return true;
}

}  // namespace openrac::renderer
