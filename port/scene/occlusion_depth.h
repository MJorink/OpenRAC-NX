// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What a level's solid terrain hides, found on the CPU: its triangles in a small depth buffer that
// errs toward the far side, and boxes tested against it. (Not where a box shows only through a gap in
// the terrain narrower than a cell, as the cells' centres miss it.) Most of a Going Commando level's ties are
// behind the terrain, and their vertices were half of the Switch's GPU frame (Dec 2026).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "renderer/math.h"

namespace openrac::scene {

class OcclusionDepth {
public:
    static constexpr int kWidth = 256;
    static constexpr int kHeight = 144;

    // A place, its fourth number unused: read four lanes at a time.
    using Point = std::array<float, 4>;

    // Empties the buffer for a camera (projection times view).
    void begin(const renderer::Mat4& view_projection);

    // Adds solid triangles seen from both sides, three indices each into `positions`, placed by
    // `matrix`. One that comes near the camera's plane is left out: it hides nothing.
    void add(
        std::span<const Point> positions,
        std::span<const std::uint32_t> indices,
        const renderer::Mat4& matrix
    );

    // Adds the triangles another one was given for the same camera: two threads fill one each.
    void merge(const OcclusionDepth& other);

    // Ends the triangles: each cell keeps the farthest of itself and its neighbours, so that one an
    // edge of the terrain runs through hides no more than what is seen past the edge.
    void finish();

    // Whether every point of the box is behind the terrain, or outside the screen beside a part that
    // is. False when in doubt, and before finish().
    bool hidden(const renderer::Vec3& low, const renderer::Vec3& high) const;

private:
    // 1 / w at the nearest triangle over the cell's centre, at the cell's farthest corner of it; 0
    // where there is none. Linear over the screen, larger nearer.
    // On the heap: a scene is made on the stack, which is 1 MB on the Switch.
    std::vector<float> m_near = std::vector<float>(kWidth * kHeight);
    std::vector<float> m_across = std::vector<float>(kWidth * kHeight);  // finish()'s first step
    std::vector<float> m_kept = std::vector<float>(kWidth * kHeight);
    renderer::Mat4 m_cells{};      // the camera's, to x and y in cells, 1 and w (divide by w)
    std::vector<Point> m_screen;   // of the positions being added: x, y (cells), 1 / w, 1
    bool m_ready = false;
};

}  // namespace openrac::scene
