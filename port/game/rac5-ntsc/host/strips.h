// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The strips that Size Matters' meshes and particles become for the window (openrac/frame.h). What
// is drawn one after the other with the same look is joined into one strip.

#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "assets/bytes.h"
#include "assets/geometry/rac5_shading.h"
#include "draw.h"
#include "openrac/frame.h"

// How fog reaches a strip.
enum class Fog {
    None,
    Even,    // the same all over: characters and plants
    ByDepth  // at every vertex
};

// What the vertices of one strip share.
struct Look {
    openrac_material material{};
    openrac_game_ui_image image{};
    bool projected = false;  // the image, as a slide on a wall
    bool glows = false;
    Fog fog = Fog::None;
    openrac::assets::f32 fog_base = 0.0f;
    openrac::assets::f32 fog_slope = 0.0f;
    openrac::assets::u32 fog_colour = 0;
};

// A strip under construction.
struct Strip {
    Look look;
    std::vector<openrac::assets::f32> positions;
    std::vector<openrac::assets::f32> coordinates;
    std::vector<openrac::assets::f32> divisors;
    std::vector<openrac::assets::u32> colours;
    // Where the vertices were in the last picture, and whether any of them was elsewhere.
    std::vector<openrac::assets::f32> previous{};
    bool moved = false;
    // Where the projected image was on the vertices then, three numbers each (its place and its
    // divisor); empty while nothing says that it moved.
    std::vector<openrac::assets::f32> slid{};
};

// A vertex on its way into a strip. The place in the texture is still to be divided by `divisor`
// when the texture is projected.
struct Vertex {
    std::array<openrac::assets::f32, 3> position{};
    std::array<openrac::assets::f32, 2> coordinates{};
    openrac::assets::u32 colour = 0;
    openrac::assets::f32 divisor = 1.0f;
    // Where it was in the last picture, when that is known (`followed`).
    std::array<openrac::assets::f32, 3> previous{};
    bool followed = false;
};

// Whether two strips can be one.
bool same_look(const Look& a, const Look& b);

// The look of a packet drawn with `draw`. `even_fog`: fogged by the depth of the mesh's origin.
Look look_of(const rac5_draw_state& draw, bool textured, bool blended, bool fogged, bool even_fog);

// A colour of four numbers from 0 to 255 as the window has it.
openrac::assets::u32 packed(const openrac::assets::rac5::Vector4& colour);

// Takes the vertices out of `strip`, and leaves it its memory.
void clear_strip(Strip& strip);

// Whether `strip` takes `count` more vertices with `look`.
bool takes(const Strip& strip, const Look& look, std::size_t count);

// Appends `vertices`, a strip of their own, to `strip`: triangles without area join the two.
void append_strip(Strip& strip, const std::vector<Vertex>& vertices);

// Says where vertices that append_strip put into `strip` from place `first` on were in the last
// picture: `previous` has three numbers for each. What joins them to the others goes along.
void set_previous(Strip& strip, std::size_t first, std::span<const openrac::assets::f32> previous);

// Says where the image that is projected on such vertices was on them: `slid` has three numbers for
// each, as Strip::slid.
void set_slid(Strip& strip, std::size_t first, std::span<const openrac::assets::f32> slid);

// Hands a strip to the window, with OPENRAC_STRIP_* `flags` more than its look asks for.
void hand_over(const Strip& strip, openrac::assets::u32 flags = 0);
