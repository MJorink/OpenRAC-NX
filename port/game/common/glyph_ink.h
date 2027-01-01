// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Visible edges of a glyph in a key or button label, in texels from its cell's top left.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace openrac::glyphs {

// Finds the outermost crossings of half opacity between texel centres along rows or columns.
// `alpha` reads one texel by line and distance along it. Outside the cell is clear.
template <typename Alpha>
std::pair<float, float> ink_span(int lines, int length, Alpha alpha) {
    float first = static_cast<float>(length);
    float last = 0.0f;

    // A stroke on any line can set either edge.
    for (int line = 0; line < lines; ++line) {
        float a = 0.0f;

        // Include the boundary just beyond the last texel.
        for (int i = 0; i <= length; ++i) {
            // Clear beyond the cell, even if another letter touches it.
            const float b = i == length ? 0.0f : alpha(line, i);

            // Interpolate the half-opacity point between adjacent texels.
            if ((a < 0.5f) != (b < 0.5f)) {
                const float edge = static_cast<float>(i) - 0.5f + (0.5f - a) / (b - a);

                first = std::min(first, edge);
                last = std::max(last, edge);
            }

            a = b;
        }
    }

    return {first, last};
}

// Ink for one immutable, decoded page. Only the thread drawing the text uses it.
class PageInk {
public:
    // Measures each cell once, including blanks. Returns false for an invalid or empty cell.
    // The caller keeps this cache with its page. Edges are relative to the cell in texels.
    [[nodiscard]] bool find(
        std::span<const std::uint8_t> rgba,
        int width,
        float opaque,
        const float cell[4],
        float ink[4]
    );

private:
    // Left, top, right and bottom in texels.
    using Box = std::array<float, 4>;

    // A measured cell, including a blank one.
    struct Entry {
        Box cell;  // Page coordinates.
        Box ink;   // Zero for a blank cell.
    };

    // Only the glyphs used in button labels, usually a few capitals.
    std::vector<Entry> m_cells;
};

inline bool PageInk::find(
    std::span<const std::uint8_t> rgba, int width, float opaque, const float cell[4], float ink[4]
) {
    // Four channels per RGBA texel.
    constexpr std::size_t kChannels = 4;

    // Check the page and the cell before converting coordinates to indices.
    if (width <= 0 || opaque <= 0.0f || cell == nullptr || ink == nullptr) {
        return false;
    }

    const std::size_t stride = static_cast<std::size_t>(width);
    const std::size_t rows = rgba.size() / kChannels / stride;

    // Each side must fit the decoded page, even when a font is only partly loaded.
    if (!(cell[0] >= 0 && cell[1] >= 0 && cell[0] < cell[2] && cell[1] < cell[3]
          && cell[2] <= static_cast<float>(width) && cell[3] <= static_cast<float>(rows))) {
        return false;
    }

    const Box box{cell[0], cell[1], cell[2], cell[3]};

    const auto found = std::ranges::find(m_cells, box, &Entry::cell);

    // A hit avoids scanning the texels again, even on the next frame.
    if (found != m_cells.end()) {
        std::ranges::copy(found->ink, ink);
        return ink[2] > 0;
    }

    // A clipped draw may have fractional edges. Only complete cells name glyphs.
    if (std::ranges::any_of(box, [](float edge) { return edge != std::floor(edge); })) {
        return false;
    }

    const int w = static_cast<int>(cell[2] - cell[0]);
    const int h = static_cast<int>(cell[3] - cell[1]);

    const std::size_t start =
        static_cast<std::size_t>(cell[1]) * stride + static_cast<std::size_t>(cell[0]);
    // Read the last channel of each RGBA texel along a row, then down a column.
    const auto alpha = [&](int y, int x) {
        const std::size_t i =
            start + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x);
        return std::min(1.0f, rgba[(i + 1) * kChannels - 1] / opaque);
    };
    const auto [left, right] = ink_span(h, w, alpha);
    const auto [top, bottom] = ink_span(w, h, [&](int x, int y) { return alpha(y, x); });

    // A blank cell supplies no visible edges.
    if (left >= right || top >= bottom) {
        m_cells.push_back({box, {}});
        return false;
    }

    m_cells.push_back({box, {left, top, right, bottom}});
    std::ranges::copy(m_cells.back().ink, ink);

    return true;
}

}  // namespace openrac::glyphs
