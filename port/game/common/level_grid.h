// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The level's own walls, ground and water as a line meets them, for a game that keeps them as a
// grid of triangles, each with the planes of its face and its edges ready, and not as the tree of
// level_walls.h. For what the port adds to the sound (sound_world.h). The game sees nothing of it:
// nothing is written, and none of its own queries is called.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "game/common/cell_walk.h"
#include "polaris/core/math.h"

namespace openrac::host {

// The grid of the level loaded. A value type; it reads `ram` as long as it lives.
class LevelGrid {
public:
    // Reads the grid whose address is in the word at guest address `root`, 0 for none, in the
    // game's main memory `ram`.
    LevelGrid(std::span<const std::uint8_t> ram, std::uint32_t root);

    // Returns whether there is a grid this can read.
    [[nodiscard]] bool there() const { return m_grid != 0; }

    // Returns where on the line from `from` to `to`, 0 to 1, the first wall is, from either side;
    // nothing when it is free. The face of a water is none, nor is one that the game's camera goes
    // through.
    [[nodiscard]] std::optional<float> first(
        const renderer::Vec3& from, const renderer::Vec3& to
    ) const;

    // Returns whether the first face on the line from `from` to `to` is a water's: with a line
    // upwards, whether `from` is under water.
    [[nodiscard]] bool water_first(const renderer::Vec3& from, const renderer::Vec3& to) const;

private:
    // A face on a line.
    struct Hit {
        float at = 0.0f;          // Where on the line, 0 to 1.
        std::uint16_t kinds = 0;  // The bits of the face's kinds.
    };

    // Returns the first face on the line that is of none of the kinds `open`.
    [[nodiscard]] std::optional<Hit> meet(
        const renderer::Vec3& from, const renderer::Vec3& to, std::uint16_t open
    ) const;
    // Puts into `nearest` the face of cell `cell` that the line from `from` along `way` meets
    // before it, if any.
    void in_cell(
        const std::array<int, 3>& cell,
        const renderer::Vec3& from,
        const renderer::Vec3& way,
        std::uint16_t open,
        std::optional<Hit>& nearest
    ) const;

    std::span<const std::uint8_t> m_ram;  // The game's memory.
    std::uint32_t m_grid = 0;             // Where the grid is in it.
    Cells m_cells;                        // Its cells,
    std::array<int, 3> m_counts{};        // and how many there are along each axis.
};

}  // namespace openrac::host
