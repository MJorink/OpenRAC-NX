// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Lines through the level's walls (level_walls.h).

#include "game/common/level_walls.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include "game/common/cell_walk.h"
#include "game/common/guest_read.h"

namespace openrac::host {
namespace {

// A cell's width in the game's units, and how many the tree has each way at most.
constexpr float kCell = 4.0f;
constexpr int kCells = 256;
// The bit of a face's type by which the games' sound and sight queries leave it out.
constexpr std::uint8_t kOpenFace = 0x80;
// The marks of the tables a map editor writes before a tree for a larger memory (rac1/host/collision.c).
constexpr std::uint32_t kEditorIndex = 0x49434C52;
constexpr std::uint32_t kEditorTree = 0x54434C52;
constexpr std::uint32_t kConsoleRam = 0x0200'0000;

// Returns `a` less `b`.
renderer::Vec3 minus(const renderer::Vec3& a, const renderer::Vec3& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

// Returns a level of the tree: the word or half word for `at` in the row at `row`, whose first index and count come
// before them; 0 outside it.
template <typename T>
std::uint32_t entry(std::span<const std::uint8_t> ram, std::uint32_t row, int at) {
    const int index = at - read_guest<std::uint16_t>(ram, row);

    if (index < 0 || index >= read_guest<std::uint16_t>(ram, row + 2)) {
        return 0;
    }

    return read_guest<T>(
        ram, row + 4 + static_cast<std::uint32_t>(index) * static_cast<std::uint32_t>(sizeof(T))
    );
}

// Returns where the line from `from` along `way` meets the triangle, 0 to 1 (Moller and Trumbore's way).
std::optional<float> meets(
    const std::array<renderer::Vec3, 3>& corners,
    const renderer::Vec3& from,
    const renderer::Vec3& way
) {
    const renderer::Vec3 first = minus(corners[1], corners[0]);
    const renderer::Vec3 second = minus(corners[2], corners[0]);
    const renderer::Vec3 across = renderer::cross(way, second);
    const float det = renderer::dot(first, across);

    // Along the face, or no face at all.
    if (std::abs(det) < 1e-6f) {
        return std::nullopt;
    }

    const renderer::Vec3 off = minus(from, corners[0]);
    const float u = renderer::dot(off, across) / det;
    const renderer::Vec3 turned = renderer::cross(off, first);
    const float v = renderer::dot(way, turned) / det;
    const float t = renderer::dot(second, turned) / det;

    if (u < 0.0f || v < 0.0f || u + v > 1.0f || t < 0.0f || t > 1.0f) {
        return std::nullopt;
    }

    return t;
}

// Returns the corner packed into `word`: x and y in 10 bits, sixteenths of a unit, and z in 12, 64ths, from the
// middle of the cell.
renderer::Vec3 corner(std::uint32_t word, const renderer::Vec3& middle) {
    const auto part = [word](int left, int right) {
        return static_cast<float>(static_cast<std::int32_t>(word << left) >> right);
    };

    return {
        middle[0] + part(22, 22) / 16.0f,
        middle[1] + part(12, 22) / 16.0f,
        middle[2] + part(0, 20) / 64.0f,
    };
}

// Returns whether every number of `point` is one, and in reach.
bool sound_point(const renderer::Vec3& point) {
    return std::ranges::all_of(point, [](float x) { return std::abs(x) < 100'000.0f; });
}

}  // namespace

LevelWalls::LevelWalls(std::span<const std::uint8_t> ram, std::uint32_t root)
    : m_ram(ram),
      m_root(root != 0 ? read_guest<std::uint32_t>(ram, root) : 0) {
    // A larger memory may hold a tree of an editor's, which is laid out otherwise.
    if (ram.size() > kConsoleRam && m_root >= 0x40
        && (read_guest<std::uint32_t>(ram, m_root - 0x38) == kEditorIndex
            || read_guest<std::uint32_t>(ram, m_root - 0x30) == kEditorTree)) {
        m_root = 0;
    }
}

std::uint32_t LevelWalls::leaf(const std::array<int, 3>& cell) const {
    const std::uint32_t layer = entry<std::uint16_t>(m_ram, m_root, cell[2]) * 4;
    const std::uint32_t row = layer != 0 ? entry<std::uint32_t>(m_ram, m_root + layer, cell[1]) : 0;
    const std::uint32_t word = row != 0 ? entry<std::uint32_t>(m_ram, m_root + row, cell[0]) : 0;

    return word != 0 ? m_root + (word >> 8) : 0;
}

std::optional<float> LevelWalls::in_cell(
    const std::array<int, 3>& cell, const renderer::Vec3& from, const renderer::Vec3& way
) const {
    const std::uint32_t at = leaf(cell);

    // Nothing is in it.
    if (at == 0) {
        return std::nullopt;
    }

    const std::uint32_t faces = read_guest<std::uint16_t>(m_ram, at);
    const std::uint32_t corners = read_guest<std::uint8_t>(m_ram, at + 2);
    const std::uint32_t quads = read_guest<std::uint8_t>(m_ram, at + 3);
    const std::uint32_t first_face = at + 4 + corners * 4;
    const std::uint32_t fourths = first_face + faces * 4;
    const auto middle = [&cell](std::size_t axis) {
        return (static_cast<float>(cell[axis]) + 0.5f) * kCell;
    };
    const renderer::Vec3 centre{middle(0), middle(1), middle(2)};
    float nearest = std::numeric_limits<float>::infinity();

    // Corners and a type; a quad is a face again with a fourth corner, which are listed behind them.
    for (std::uint32_t n = 0; n < faces + quads; ++n) {
        const bool again = n >= faces;
        const std::uint32_t face = first_face + (again ? n - faces : n) * 4;
        std::array<std::uint8_t, 3> index{
            read_guest<std::uint8_t>(m_ram, face),
            read_guest<std::uint8_t>(m_ram, face + (again ? 2 : 1)),
            read_guest<std::uint8_t>(m_ram, again ? fourths + n - faces : face + 2),
        };

        // Open, or not a face of this leaf.
        if ((read_guest<std::uint8_t>(m_ram, face + 3) & kOpenFace) != 0
            || std::ranges::max(index) >= corners) {
            continue;
        }

        Triangle triangle{};

        for (std::size_t c = 0; c < 3; ++c) {
            triangle[c] = corner(read_guest<std::uint32_t>(m_ram, at + 4 + index[c] * 4u), centre);
        }

        if (const std::optional<float> t = meets(triangle, from, way)) {
            nearest = std::min(nearest, *t);
        }
    }

    return nearest <= 1.0f ? std::optional(nearest) : std::nullopt;
}

std::optional<float> LevelWalls::first(const renderer::Vec3& from, const renderer::Vec3& to) const {
    // No level, or a place that is none.
    if (!there() || !sound_point(from) || !sound_point(to)) {
        return std::nullopt;
    }

    const renderer::Vec3 way = minus(to, from);
    std::optional<float> found;

    // A face is listed in every cell it is in, so the first cell with a hit has the nearest, near
    // enough. No more cells than there are.
    walk_cells(
        {.low = {}, .size = {kCell, kCell, kCell}},
        from,
        to,
        kCells * 3,
        [&](const std::array<int, 3>& cell, float /*until*/) {
            found = in_cell(cell, from, way);

            return found.has_value();
        }
    );

    return found;
}

}  // namespace openrac::host
