// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What Size Matters draws under and over the world of a frame: the quads of its 2D, and the models
// that it draws among them with a camera of their own (a weapon in a menu), in the order of
// drawing.

#pragma once

#include <array>
#include <variant>
#include <vector>

#include "assets/bytes.h"
#include "draw.h"
#include "strips.h"

// The parts of a frame before or after its world.
class Layer {
public:
    // Adds a quad.
    void add(const openrac_game_ui_item& item);

    // Makes the depth in the rectangle `rect` (left, top, right, bottom, in pixels) `depth`, of the
    // chip's 24 bits.
    void add_depth(const std::array<openrac::assets::f32, 4>& rect, openrac::assets::u32 depth);

    // Keeps the picture as it is then as port picture `id`.
    void add_snapshot(openrac::assets::u32 id);

    // Makes port picture `id` the last frame, of the frames that have the same `run`.
    void add_previous(openrac::assets::u32 id, openrac::assets::u32 run);

    // Fills the whole picture with `colour`, by `blend` (OPENRAC_BLEND_*).
    void add_fill(openrac::assets::u32 colour, int blend);

    // Adds a strip whose `vertices` are in the world, as the camera of `draw` sees it. `whole`:
    // that camera's picture is as wide as the window's.
    void add_seen(
        const rac5_draw_state& draw, Look look, const std::vector<Vertex>& vertices, bool whole
    );

    // Adds a strip whose vertices are in 2D pixels, with a depth from 0 to 1.
    void add_strip(const Look& look, const std::vector<Vertex>& vertices, bool whole);

    // Hands everything to the window, the quads where they are seen over a film when `in_film`.
    void hand_over(bool in_film) const;

    // Whether nothing is in the layer.
    [[nodiscard]] bool empty() const { return m_parts.empty(); }

    // Empties the layer.
    void clear() { m_parts.clear(); }

private:
    // A strip of the picture, cut to `clip` if there is one.
    struct Model {
        Strip strip;
        bool whole = false;
        bool clipped = false;
        std::array<openrac::assets::f32, 4> clip{};
    };

    // A rectangle that has its depth changed.
    struct Depth {
        std::array<openrac::assets::f32, 4> rect{};
        openrac::assets::u32 depth = 0;
    };

    // A port picture that is taken.
    struct Snapshot {
        openrac::assets::u32 id = 0;
    };

    // The last frame as a port picture.
    struct Previous {
        openrac::assets::u32 id = 0;
        openrac::assets::u32 run = 0;
    };

    // A colour over everything.
    struct Fill {
        openrac::assets::u32 colour = 0;
        int blend = 0;
    };

    static void hand_over_model(const Model& model);

    std::vector<std::variant<openrac_game_ui_item, Model, Depth, Snapshot, Previous, Fill>> m_parts;
};
