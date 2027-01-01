// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's state (draw.h) as the shading of its meshes takes it. See mesh_state.h.

#include "mesh_state.h"

#include <cstddef>

using openrac::assets::f32;
using openrac::assets::rac5::Matrix;
using openrac::assets::rac5::MeshKind;
using openrac::assets::rac5::MeshState;
using openrac::assets::rac5::PointLight;
using openrac::assets::rac5::Vector3;
using openrac::assets::rac5::Vector4;

Matrix matrix_of(const f32 (&m)[4][4]) {
    Matrix out{};

    for (std::size_t c = 0; c < 4; c++) {
        out[c] = {m[c][0], m[c][1], m[c][2], m[c][3]};
    }

    return out;
}

namespace {

Vector3 three(const f32 (&row)[4]) {
    return {row[0], row[1], row[2]};
}

Vector4 four(const f32 (&row)[4]) {
    return {row[0], row[1], row[2], row[3]};
}

}  // namespace

MeshState shading_of(const rac5_draw_state& draw, MeshKind kind) {
    MeshState state;
    const Matrix unit{
        Vector4{1, 0, 0, 0}, Vector4{0, 1, 0, 0}, Vector4{0, 0, 1, 0}, Vector4{0, 0, 0, 1}
    };

    state.world = matrix_of(draw.world);
    state.view = state.projection = state.screen = unit;
    state.normal_scale = draw.normal_scale[0];

    if (draw.projected != 0) {
        state.projected = matrix_of(draw.texture);
    }

    // A plant's texture is never moved.
    if (kind != MeshKind::Shrub) {
        state.uv_scale = {draw.uv[0], draw.uv[1]};
        state.uv_offset = {draw.uv[2], draw.uv[3]};
    }

    if (kind == MeshKind::Static) {
        const f32(&point)[4] = draw.light[RAC5_LIGHT_POINT];
        const f32(&colour)[4] = draw.light[RAC5_LIGHT_POINT_COLOUR];

        state.point_light = PointLight{three(point), point[3], three(colour)};
        state.position_scale = colour[3];
        state.tint = four(draw.light[RAC5_LIGHT_AMBIENT]);

        return state;
    }

    // The three lights, by axis and by colour.
    for (std::size_t i = 0; i < 3; i++) {
        state.light_directions[i] = three(draw.light[RAC5_LIGHT_DIRECTIONS + i]);
        state.light_colours[i] = three(draw.light[RAC5_LIGHT_COLOURS + i]);
    }

    state.ambient = four(draw.light[RAC5_LIGHT_AMBIENT]);
    state.added = three(draw.added);
    state.tint = four(draw.tint);

    // Only characters have bones.
    if (kind == MeshKind::Skinned) {
        for (std::size_t bone = 0; bone < state.bones.size(); bone++) {
            state.bones[bone].matrix = matrix_of(draw.bones[bone].matrix);
            state.bones[bone].inverse_scale = three(draw.bones[bone].inverse_scale);
        }

        state.several_bones = draw.one_bone == 0;
    }

    return state;
}
