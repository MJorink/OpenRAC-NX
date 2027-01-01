// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The level's own walls and ground as a line meets them, read from the game's memory: for what the port adds to the
// sound (sound_world.h). The three PS2 games keep them alike (rac1/host/collision.c, rac2/host/collision_triangles.c,
// rac3's collision_load): a tree of cells four units wide, whose leaves hold packed corners and faces. The game sees
// nothing of it: nothing is written, and none of its own queries is called.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "polaris/core/math.h"

namespace openrac::host {

// The walls of the level loaded. A value type; it reads `ram` as long as it lives.
class LevelWalls {
public:
    // Reads the tree whose first word is at guest address `root`, 0 for none, in the game's main memory `ram`.
    LevelWalls(std::span<const std::uint8_t> ram, std::uint32_t root);

    // Returns whether there is a tree this can read. One a map editor wrote for a larger memory is none.
    [[nodiscard]] bool there() const { return m_root != 0; }

    // Returns where on the line from `from` to `to`, 0 to 1, the first wall is, from either side; nothing when it is
    // free. A face the games let sound and sight through is none (bit 7 of its type).
    [[nodiscard]] std::optional<float> first(
        const renderer::Vec3& from, const renderer::Vec3& to
    ) const;

private:
    // A triangle's corners.
    using Triangle = std::array<renderer::Vec3, 3>;

    // Returns the leaf of cell `cell`, 0 for none.
    [[nodiscard]] std::uint32_t leaf(const std::array<int, 3>& cell) const;
    // Returns where the line from `from` along `way` first meets a face of `cell`, up to 1.
    [[nodiscard]] std::optional<float> in_cell(
        const std::array<int, 3>& cell, const renderer::Vec3& from, const renderer::Vec3& way
    ) const;

    std::span<const std::uint8_t> m_ram;  // The game's memory.
    std::uint32_t m_root = 0;             // Where the tree is in it.
};

}  // namespace openrac::host
