// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The way of a line through a level cut into cells, for the readers of the levels' collision
// (level_walls.h, level_grid.h).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

#include "polaris/core/math.h"

namespace openrac::host {

// How a level is cut: where the cell numbered 0 begins, and how wide each is.
struct Cells {
    renderer::Vec3 low{};
    renderer::Vec3 size{};
};

// Calls `visit(cell, until)` for the cells on the line from `from` to `to` in their order, `cell`
// by its number along each axis and `until` being how far on the line, 0 to 1, the next one begins.
// It ends with the line, when `visit` returns true, or after `most` cells.
template <typename Visit>
void walk_cells(
    const Cells& cells,
    const renderer::Vec3& from,
    const renderer::Vec3& to,
    int most,
    const Visit& visit
) {
    std::array<int, 3> cell{};
    std::array<int, 3> step{};
    std::array<float, 3> next{};   // How far on the way the next cell begins, by axis,
    std::array<float, 3> width{};  // and how far one is from the next.

    for (std::size_t axis = 0; axis < 3; ++axis) {
        const float start = from[axis] - cells.low[axis];
        const float way = to[axis] - from[axis];

        cell[axis] = static_cast<int>(std::floor(start / cells.size[axis]));
        step[axis] = way < 0.0f ? -1 : 1;
        const float edge =
            static_cast<float>(cell[axis] + (step[axis] > 0 ? 1 : 0)) * cells.size[axis];
        const bool moves = std::abs(way) > 1e-6f;

        next[axis] = moves ? (edge - start) / way : std::numeric_limits<float>::infinity();
        width[axis] =
            moves ? cells.size[axis] / std::abs(way) : std::numeric_limits<float>::infinity();
    }

    // Cell by cell, always over the nearest border.
    for (int n = 0; n < most; ++n) {
        const auto axis = static_cast<std::size_t>(std::ranges::min_element(next) - next.begin());

        // Enough was found, or the line ends in this one.
        if (visit(cell, next[axis]) || next[axis] > 1.0f) {
            break;
        }

        cell[axis] += step[axis];
        next[axis] += width[axis];
    }
}

}  // namespace openrac::host
