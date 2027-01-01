// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// See strips.h.

#include "strips.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

using openrac::assets::f32;
using openrac::assets::u32;
using openrac::assets::rac5::Vector4;

namespace {

// Whether all of the colour is left at every depth. In a level without fog it begins and ends at the
// same depth, and the game, which divides by the difference, has the console's largest number here,
// which a graphics card cannot count with.
bool no_fog(const rac5_draw_state& draw) {
    return draw.fog_base >= 255.0f && draw.fog_slope >= 0.0f;
}

// How far before the camera the origin of the mesh is.
f32 depth_of_origin(const rac5_draw_state& draw) {
    std::array<f32, 4> seen{};

    // The world matrix's last column is the origin.
    for (std::size_t r = 0; r < 4; r++) {
        for (std::size_t c = 0; c < 4; c++) {
            seen[r] += draw.view[c][r] * draw.world[3][c];
        }
    }

    f32 depth = 0.0f;

    for (std::size_t c = 0; c < 4; c++) {
        depth += draw.projection[c][3] * seen[c];
    }

    return depth;
}

// Makes room for `count` more vertices in `strip`.
void make_room(Strip& strip, std::size_t count) {
    const std::size_t all = strip.colours.size() + count;

    strip.positions.resize(all * 3);
    strip.coordinates.resize(all * 2);
    strip.divisors.resize(all);
    strip.previous.resize(all * 3);
    strip.colours.resize(all);

    if (!strip.slid.empty()) {
        strip.slid.resize(all * 3);
    }
}

// Returns the last vertex of `strip`, which has one.
Vertex last_vertex(const Strip& strip) {
    const std::size_t n = strip.colours.size() - 1;
    Vertex vertex;

    std::copy_n(&strip.positions[n * 3], 3, vertex.position.begin());
    std::copy_n(&strip.coordinates[n * 2], 2, vertex.coordinates.begin());
    vertex.colour = strip.colours[n];
    vertex.divisor = strip.divisors[n];
    std::copy_n(&strip.previous[n * 3], 3, vertex.previous.begin());
    vertex.followed = true;

    return vertex;
}

// How many times the last of `count` vertices is there again before the next strip: an even number
// comes before that one's first, so that every triangle keeps its side.
std::size_t ends_after(std::size_t count) {
    return count % 2 + 1;
}

// Makes `vertex` number `n` of `strip`, which has room for it.
void set_vertex(Strip& strip, std::size_t n, const Vertex& vertex) {
    const auto& previous = vertex.followed ? vertex.previous : vertex.position;

    std::copy_n(vertex.position.begin(), 3, &strip.positions[n * 3]);
    std::copy_n(vertex.coordinates.begin(), 2, &strip.coordinates[n * 2]);
    std::copy_n(previous.begin(), 3, &strip.previous[n * 3]);
    strip.divisors[n] = vertex.divisor;
    strip.moved = strip.moved || previous != vertex.position;
    strip.colours[n] = vertex.colour;

    // The image is where it was, until set_slid says more.
    if (!strip.slid.empty()) {
        std::copy_n(vertex.coordinates.begin(), 2, &strip.slid[n * 3]);
        strip.slid[n * 3 + 2] = vertex.divisor;
    }
}

}  // namespace

bool same_look(const Look& a, const Look& b) {
    // Both records are plain numbers, set from zero.
    return std::memcmp(&a.material, &b.material, sizeof(a.material)) == 0
           && std::memcmp(&a.image, &b.image, sizeof(a.image)) == 0 && a.projected == b.projected
           && a.glows == b.glows && a.fog == b.fog && a.fog_base == b.fog_base
           && a.fog_slope == b.fog_slope && a.fog_colour == b.fog_colour;
}

Look look_of(const rac5_draw_state& draw, bool textured, bool blended, bool fogged, bool even_fog) {
    Look look;

    look.material = rac5_draw_material(&draw, textured ? 1 : 0, blended ? 1 : 0);
    look.glows = draw.glows != 0;

    if (textured) {
        look.image = draw.image;
        look.projected = draw.projected != 0;
    }

    // The window has no fog without a texture, nor does the game.
    if (!fogged || !textured) {
        return look;
    }

    if (no_fog(draw)) {
        return look;
    }

    look.fog = Fog::ByDepth;
    look.fog_base = draw.fog_base;
    look.fog_slope = draw.fog_slope;
    look.fog_colour = draw.fog_colour;

    if (even_fog) {
        const f32 depth = depth_of_origin(draw);
        const f32 part = depth != 0.0f ? draw.fog_base + draw.fog_slope / depth : 255.0f;

        look.fog = Fog::Even;
        look.fog_base = std::floor(std::clamp(part, 0.0f, 255.0f));
        look.fog_slope = 0.0f;
    }

    return look;
}

void clear_strip(Strip& strip) {
    strip.positions.clear();
    strip.coordinates.clear();
    strip.divisors.clear();
    strip.colours.clear();
    strip.previous.clear();
    strip.moved = false;
    strip.slid.clear();
}

bool takes(const Strip& strip, const Look& look, std::size_t count) {
    // Up to three more join it to what is there.
    return same_look(strip.look, look)
           && strip.colours.size() + count + 3 <= OPENRAC_STRIP_MOST_VERTICES;
}

void append_strip(Strip& strip, const std::vector<Vertex>& vertices) {
    const std::size_t there = strip.colours.size();

    if (vertices.empty()) {
        return;
    }

    if (there == 0) {
        make_room(strip, vertices.size());
    } else {
        const Vertex end = last_vertex(strip);
        const std::size_t ends = ends_after(there);

        make_room(strip, ends + 1 + vertices.size());

        for (std::size_t n = 0; n < ends; n++) {
            set_vertex(strip, there + n, end);
        }

        set_vertex(strip, there + ends, vertices.front());
    }

    // They are the last.
    const std::size_t first = strip.colours.size() - vertices.size();

    for (std::size_t n = 0; n < vertices.size(); n++) {
        set_vertex(strip, first + n, vertices[n]);
    }
}

void set_previous(Strip& strip, std::size_t first, std::span<const f32> previous) {
    const std::size_t end = first + previous.size() / 3;

    const auto put = [&strip](std::size_t vertex, std::span<const f32> place) {
        std::ranges::copy(place, &strip.previous[vertex * 3]);
    };

    if (previous.empty()) {
        return;
    }

    strip.moved = true;
    put(first, previous);

    // The first is there once more, before itself.
    if (first > 0) {
        put(first - 1, previous.first(3));
    }

    // The last is repeated where another strip comes after it.
    if (end < strip.colours.size()) {
        for (std::size_t n = 0; n < ends_after(end); n++) {
            put(end + n, previous.last(3));
        }
    }
}

void set_slid(Strip& strip, std::size_t first, std::span<const f32> slid) {
    // The first that says so: the image stays on all before it.
    if (strip.slid.empty()) {
        for (std::size_t n = 0; n < strip.colours.size(); n++) {
            strip.slid.insert(
                strip.slid.end(),
                {strip.coordinates[n * 2], strip.coordinates[n * 2 + 1], strip.divisors[n]}
            );
        }
    }

    // What joins them to the others has no area, wherever the image is.
    std::ranges::copy(slid, strip.slid.begin() + static_cast<std::ptrdiff_t>(first * 3));
}

u32 packed(const Vector4& colour) {
    u32 out = 0;

    for (std::size_t c = 0; c < 4; c++) {
        out |= static_cast<u32>(std::clamp(colour[c], 0.0f, 255.0f)) << (8 * c);
    }

    return out;
}

void hand_over(const Strip& strip, u32 flags) {
    openrac_frame_strip_desc out{};

    out.count = static_cast<u32>(strip.colours.size());
    out.position = strip.positions.data();
    out.st = strip.coordinates.data();
    out.rgba = strip.colours.data();
    out.material = strip.look.material;

    // The alpha says what glows, and no strip of this game reads it.
    if (out.material.writes == OPENRAC_MATERIAL_WRITE_COLOUR) {
        out.material.writes = OPENRAC_MATERIAL_WRITE_COLOUR & ~OPENRAC_MATERIAL_WRITE_ALPHA;
    }

    out.image = strip.look.image;
    out.q = strip.divisors.data();
    out.previous = strip.moved ? strip.previous.data() : nullptr;
    out.previous_st = strip.slid.empty() ? nullptr : strip.slid.data();
    out.flags =
        flags | OPENRAC_STRIP_ALPHA_TEST | (strip.look.projected ? OPENRAC_STRIP_PROJECTED : 0u);
    out.fog_colour = strip.look.fog_colour;
    out.fog[0] = strip.look.fog_slope;
    out.fog[1] = strip.look.fog_base;
    out.fog[2] = 0.0f;
    out.fog[3] = 255.0f;

    if (strip.look.fog != Fog::None) {
        // This game's fog is a base plus a slope over the depth.
        out.flags |= OPENRAC_STRIP_FOG;
        out.flags |= strip.look.fog == Fog::Even ? 0u : OPENRAC_STRIP_FOG_INVERSE;
    }

    (void)openrac_frame_strip(&out);
}
