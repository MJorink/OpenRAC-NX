// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace openrac::scene {
struct Vertex;

// Points `indices` that name byte-identical vertices at the lowest of them. The triangles, their order and
// what they draw stay the same; the GPU runs its vertex shader once where triangles then share a vertex. The
// disc's shrubs repeat a strip's vertices (Novalis: 1.44 runs a triangle, 1.11 after). Indices past the
// vertices are left alone. Returns how many indices changed.
std::size_t join_equal_vertices(std::span<const Vertex> vertices, std::span<std::uint32_t> indices);
}  // namespace openrac::scene
