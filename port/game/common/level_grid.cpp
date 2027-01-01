// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Lines through a grid of triangles (level_grid.h).

#include "game/common/level_grid.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "game/common/guest_read.h"

namespace openrac::host {
namespace {

// Where the grid keeps the address of its faces, the number of faces in each cell, and each cell's
// list of them, by their numbers in 16 bits; then how many cells there are, how wide each is, and
// where the first begins.
constexpr std::uint32_t kFaces = 0x0C;
constexpr std::uint32_t kInCell = 0x10;
constexpr std::uint32_t kLists = 0x14;
constexpr std::uint32_t kCounts = 0x1C;
constexpr std::uint32_t kSize = 0x28;
constexpr std::uint32_t kLow = 0x34;
// A face: its plane and those of its three edges, four floats each, whose outside is where they are
// above 0, and the bits of its kinds.
constexpr std::uint32_t kFaceBytes = 0x4C;
constexpr std::uint32_t kPlane = 0x08;
constexpr std::uint32_t kEdges = 0x18;
constexpr std::uint32_t kPlaneBytes = 0x10;
constexpr std::uint32_t kKinds = 0x48;
// The kinds that are no wall: a water's surface, and what the camera goes through.
constexpr std::uint16_t kWater = 0x08;
constexpr std::uint16_t kNotForCamera = 0x10;
// More cells along an axis than any level has.
constexpr int kMostCells = 1024;

// A plane: a direction, and how far the origin is on that side of it.
using Plane = std::array<float, 4>;

// Returns how far `point` is on the plane's side.
float side(const Plane& plane, const renderer::Vec3& point) {
    return plane[0] * point[0] + plane[1] * point[1] + plane[2] * point[2] + plane[3];
}

// Returns whether every number of `point` is one, and in reach.
bool sound_point(const renderer::Vec3& point) {
    return std::ranges::all_of(point, [](float x) { return std::abs(x) < 100'000.0f; });
}

}  // namespace

LevelGrid::LevelGrid(std::span<const std::uint8_t> ram, std::uint32_t root)
    : m_ram(ram),
      m_grid(root != 0 ? read_guest<std::uint32_t>(ram, root) : 0) {
    // No level is loaded.
    if (m_grid == 0) {
        return;
    }

    for (std::uint32_t axis = 0; axis < 3; ++axis) {
        m_counts[axis] = read_guest<std::int32_t>(ram, m_grid + kCounts + axis * 4);
        m_cells.size[axis] = read_guest<float>(ram, m_grid + kSize + axis * 4);
        m_cells.low[axis] = read_guest<float>(ram, m_grid + kLow + axis * 4);

        // Something else is there.
        if (m_counts[axis] < 1 || m_counts[axis] > kMostCells || !(m_cells.size[axis] > 0.01f)
            || !(std::abs(m_cells.low[axis]) < 100'000.0f)) {
            m_grid = 0;
            return;
        }
    }
}

void LevelGrid::in_cell(
    const std::array<int, 3>& cell,
    const renderer::Vec3& from,
    const renderer::Vec3& way,
    std::uint16_t open,
    std::optional<Hit>& nearest
) const {
    // Outside the level there is nothing.
    for (std::size_t axis = 0; axis < 3; ++axis) {
        if (cell[axis] < 0 || cell[axis] >= m_counts[axis]) {
            return;
        }
    }

    const auto number =
        static_cast<std::uint32_t>((cell[2] * m_counts[1] + cell[1]) * m_counts[0] + cell[0]);
    const auto count = read_guest<std::uint16_t>(
        m_ram, read_guest<std::uint32_t>(m_ram, m_grid + kInCell) + number * 2
    );
    const auto list = read_guest<std::uint32_t>(
        m_ram, read_guest<std::uint32_t>(m_ram, m_grid + kLists) + number * 4
    );
    const auto faces = read_guest<std::uint32_t>(m_ram, m_grid + kFaces);

    for (std::uint32_t n = 0; n < count; ++n) {
        const std::uint32_t face =
            faces + read_guest<std::uint16_t>(m_ram, list + n * 2) * kFaceBytes;
        const auto kinds = read_guest<std::uint16_t>(m_ram, face + kKinds);
        const auto plane = read_guest<Plane>(m_ram, face + kPlane);
        const float speed = plane[0] * way[0] + plane[1] * way[1] + plane[2] * way[2];

        // Open, or along the line.
        if ((kinds & open) != 0 || std::abs(speed) < 1e-6f) {
            continue;
        }

        const float at = -side(plane, from) / speed;

        // Before it, behind it, or behind another.
        if (!(at >= 0.0f) || at > (nearest ? nearest->at : 1.0f)) {
            continue;
        }

        const renderer::Vec3 point{
            from[0] + way[0] * at, from[1] + way[1] * at, from[2] + way[2] * at
        };
        bool inside = true;

        for (std::uint32_t edge = 0; edge < 3; ++edge) {
            inside = inside
                     && side(read_guest<Plane>(m_ram, face + kEdges + edge * kPlaneBytes), point)
                            <= 0.0f;
        }

        if (inside) {
            nearest = {at, kinds};
        }
    }
}

std::optional<LevelGrid::Hit> LevelGrid::meet(
    const renderer::Vec3& from, const renderer::Vec3& to, std::uint16_t open
) const {
    // No level, or a place that is none.
    if (!there() || !sound_point(from) || !sound_point(to)) {
        return std::nullopt;
    }

    const renderer::Vec3 way{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    std::optional<Hit> nearest;

    // A face is listed in every cell it is in: one that is met further on may have another before
    // it.
    walk_cells(m_cells, from, to, kMostCells * 3, [&](const std::array<int, 3>& cell, float until) {
        in_cell(cell, from, way, open, nearest);

        return nearest && nearest->at <= until;
    });

    return nearest;
}

std::optional<float> LevelGrid::first(const renderer::Vec3& from, const renderer::Vec3& to) const {
    const std::optional<Hit> hit = meet(from, to, kWater | kNotForCamera);

    return hit ? std::optional(hit->at) : std::nullopt;
}

bool LevelGrid::water_first(const renderer::Vec3& from, const renderer::Vec3& to) const {
    const std::optional<Hit> hit = meet(from, to, kNotForCamera);

    return hit && (hit->kinds & kWater) != 0;
}

}  // namespace openrac::host
