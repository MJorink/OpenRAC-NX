// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What draws Size Matters' meshes in C++, between its two files: mesh_strips.cpp (the players'
// picture) and shadows.cpp (the shadows' squares). mesh_state.cpp turns the game's state (draw.h)
// into the shading's.

#pragma once

#include <vector>

#include "assets/geometry/rac5_mesh.h"
#include "assets/geometry/rac5_shading.h"
#include "draw.h"

// The four columns `m` as the shading has a matrix.
openrac::assets::rac5::Matrix matrix_of(const float (&m)[4][4]);

// The game's state for the shading of a mesh of `kind`, with the camera left out: the window has
// its own.
openrac::assets::rac5::MeshState shading_of(
    const rac5_draw_state& draw, openrac::assets::rac5::MeshKind kind
);

// Whether what is drawn with `draw` goes into one of the shadows' squares.
bool in_shadow_square(const rac5_draw_state& draw);

// Draws a mesh into that square.
void draw_silhouette(
    const rac5_draw_state& draw,
    openrac::assets::rac5::MeshKind kind,
    const std::vector<openrac::assets::rac5::MeshPacket>& packets
);
