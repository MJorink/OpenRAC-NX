// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// See layer.h.

#include "layer.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "assets/geometry/rac5_shading.h"
#include "mesh_state.h"
#include "openrac/frame.h"

namespace {

using openrac::assets::f32;
using openrac::assets::u32;
using openrac::assets::rac5::Matrix;
using openrac::assets::rac5::Vector4;

// The way from the world onto the chip's picture, before the division.
struct Sight {
    Matrix matrix{};
    f32 nearest = 1.0f;  // the depth of the camera's near plane
};

// `a` times `b`: `b` first.
Matrix product(const Matrix& a, const Matrix& b) {
    Matrix out{};

    for (std::size_t column = 0; column < 4; column++) {
        for (std::size_t row = 0; row < 4; row++) {
            for (std::size_t k = 0; k < 4; k++) {
                out[column][row] += a[k][row] * b[column][k];
            }
        }
    }

    return out;
}

// What the camera of `draw` sees.
Sight sight_of(const rac5_draw_state& draw) {
    const Matrix screen = matrix_of(draw.screen);

    return {
        product(screen, product(matrix_of(draw.projection), matrix_of(draw.view))),
        screen[3][2] + std::abs(screen[2][2])
    };
}

// The vertex as the camera sees it: in the game's 2D pixels from the top left, with a depth from 0
// to 1. None behind the camera.
std::optional<Vertex> seen(const Sight& sight, const Vertex& vertex, bool projected) {
    // The chip has the picture's middle at 2048, 2048.
    constexpr f32 kLeft = 2048.0f - RAC5_SCREEN_WIDTH / 2.0f;
    constexpr f32 kTop = 2048.0f - RAC5_SCREEN_HEIGHT / 2.0f;
    Vector4 at{};

    for (std::size_t row = 0; row < 4; row++) {
        at[row] = sight.matrix[0][row] * vertex.position[0]
                  + sight.matrix[1][row] * vertex.position[1]
                  + sight.matrix[2][row] * vertex.position[2] + sight.matrix[3][row];
    }

    // Behind the camera, or in its middle.
    if (!(at[3] > 0.0f)) {
        return std::nullopt;
    }

    const f32 part = 1.0f / at[3];

    // The place in the texture is divided at every pixel, by a number that goes evenly over the
    // screen.
    return Vertex{
        {at[0] * part - kLeft, at[1] * part - kTop, at[2] * part / sight.nearest},
        {vertex.coordinates[0] * part, vertex.coordinates[1] * part},
        vertex.colour,
        (projected ? vertex.divisor : 1.0f) * part
    };
}

}  // namespace

void Layer::add(const openrac_game_ui_item& item) {
    m_parts.emplace_back(item);
}

void Layer::add_depth(const std::array<f32, 4>& rect, u32 depth) {
    m_parts.emplace_back(Depth{rect, depth});
}

void Layer::add_snapshot(u32 id) {
    m_parts.emplace_back(Snapshot{id});
}

void Layer::add_previous(u32 id, u32 run) {
    m_parts.emplace_back(Previous{id, run});
}

void Layer::add_fill(u32 colour, int blend) {
    m_parts.emplace_back(Fill{colour, blend});
}

void Layer::add_strip(const Look& look, const std::vector<Vertex>& vertices, bool whole) {
    // Two make no triangle.
    if (vertices.size() < 3) {
        return;
    }

    const bool clipped = rac5_draw.clipped != 0;
    const std::array<f32, 4> clip = std::to_array(rac5_draw.clip);
    Model* last = m_parts.empty() ? nullptr : std::get_if<Model>(&m_parts.back());

    // Joined to the part before when that is a strip of the same kind.
    if (last == nullptr || !takes(last->strip, look, vertices.size()) || last->whole != whole
        || last->clipped != clipped || (clipped && last->clip != clip)) {
        last = &std::get<Model>(
            m_parts.emplace_back(Model{{look, {}, {}, {}, {}}, whole, clipped, clip})
        );
    }

    append_strip(last->strip, vertices);
}

void Layer::add_seen(
    const rac5_draw_state& draw, Look look, const std::vector<Vertex>& vertices, bool whole
) {
    const Sight sight = sight_of(draw);
    std::vector<Vertex> run;

    const bool projected = look.projected;

    // The 2D layer has no fog, and divides every texture.
    look.fog = Fog::None;
    look.projected = (look.material.flags & OPENRAC_MATERIAL_UNTEXTURED) == 0;

    for (const Vertex& vertex : vertices) {
        const std::optional<Vertex> on_picture = seen(sight, vertex, projected);

        if (on_picture) {
            run.push_back(*on_picture);
            continue;
        }

        // The triangles of a vertex behind the camera are left out, and the strip goes on after it.
        add_strip(look, run, whole);
        run.clear();
    }

    add_strip(look, run, whole);
}

void Layer::hand_over_model(const Model& model) {
    if (model.clipped) {
        openrac_frame_scissor(model.clip.data());
    }

    openrac_frame_wide(model.whole ? 1 : 0);
    ::hand_over(model.strip, OPENRAC_STRIP_SCREEN);
    openrac_frame_wide(0);

    if (model.clipped) {
        openrac_frame_scissor(nullptr);
    }
}

void Layer::hand_over(bool in_film) const {
    constexpr int kDepthBits = 24;

    for (const auto& part : m_parts) {
        if (const auto* item = std::get_if<openrac_game_ui_item>(&part)) {
            openrac_game_ui_item placed = *item;

            if (in_film) {
                rac5_film_place(&placed);
            }

            (void)openrac_frame_ui_item(&placed);
        } else if (const auto* model = std::get_if<Model>(&part)) {
            hand_over_model(*model);
        } else if (const auto* depth = std::get_if<Depth>(&part)) {
            (void)openrac_frame_fill_depth(
                depth->rect.data(),
                0,
                OPENRAC_BLEND_OPAQUE,
                depth->depth,
                kDepthBits,
                OPENRAC_DEPTH_ALWAYS,
                OPENRAC_WRITE_DEPTH
            );
        } else if (const auto* snapshot = std::get_if<Snapshot>(&part)) {
            openrac_frame_snapshot(snapshot->id);
        } else if (const auto* previous = std::get_if<Previous>(&part)) {
            openrac_frame_previous(previous->id, previous->run);
        } else if (const auto* fill = std::get_if<Fill>(&part)) {
            openrac_frame_fill(nullptr, fill->colour, fill->blend | OPENRAC_PICTURE_WHOLE);
        }
    }
}
