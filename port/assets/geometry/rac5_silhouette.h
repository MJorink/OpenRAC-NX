// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' shadow pictures: the shape of a body from above, in one colour.
//
// The game draws a body into a small square of the graphics chip's memory, 128 pixels a side, and
// then projects that picture on the ground. Here the picture is made without the chip, a little larger
// and with soft edges, from the triangles of the body as they lie in the square.

#pragma once

#include <array>
#include <vector>

#include "assets/bytes.h"

namespace openrac::assets::rac5 {

// One shadow picture under construction. A value; it owns its pixels.
class Silhouette {
public:
    // The side of the game's square and of this one, in pixels.
    static constexpr int kGameSide = 128;
    static constexpr int kSide = 256;

    // A colour: red, green, blue, each to 0xFF.
    using Colour = std::array<u8, 3>;

    // Makes an empty picture. It keeps `bits` of each part of a colour, as the game's square does: 8,
    // or 5 in one of 16 bits a pixel, where every step of `fill` and `spread` loses the rest.
    explicit Silhouette(int bits = 8);

    // Empties the picture.
    void clear();

    // Whether nothing was drawn since the picture was emptied.
    [[nodiscard]] bool empty() const { return m_empty; }

    // Draws a triangle in `colour`. Its corners are across and down from the picture's top left, in
    // the game's pixels; what lies outside is cut.
    void fill(const std::array<std::array<f32, 2>, 3>& corners, const Colour& colour);

    // Makes the colour brighter and its edges softer as the game does: by four copies of the picture
    // over itself, moved left, right, up and down by `pixels` of the game's.
    void spread(int pixels);

    // Returns the picture, rows top first, four bytes a pixel: the colour, and 0x80 where the body is. The edges are smoothed, and the outermost pixels are clear, so that a picture held
    // at its edge shows nothing past it.
    [[nodiscard]] std::vector<u8> rgba() const;

private:
    // One byte for each pixel, by rows.
    using Plane = std::vector<u8>;

    // A part of the picture: from `left` and `top` to before `right` and `bottom`.
    struct Box {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;

        // Whether no pixel is in it.
        [[nodiscard]] bool empty() const { return left >= right || top >= bottom; }

        // Grows to hold `other` as well.
        void take(const Box& other);

        // Returns it moved, without what is then outside the picture.
        [[nodiscard]] Box moved(int across, int down) const;
    };

    Plane m_cover;                    // 1 where the body is.
    std::array<Plane, 3> m_colour{};  // The parts of the colour there, else 0.
    Box m_box;                        // Everything outside is 0. A body is a small part of it.
    int m_mask;                       // The bits of a part that are kept.
    bool m_empty = true;              // Nothing was drawn.
};

}  // namespace openrac::assets::rac5
