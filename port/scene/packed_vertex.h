// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A Vertex without its position in 44 bytes rather than 60, for the GPU to fetch: what every draw
// reads, and what only lit or skinned vertices do.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace openrac::scene {

struct Vertex;

struct PackedSurface {
    float uv[2];
    std::uint16_t colour[4];   // half floats
    std::uint16_t light_slot;  // half float
    std::uint16_t unused;
};

struct PackedSkin {
    float normal[3];
    std::uint16_t weights[4];  // half floats
    std::uint8_t joints[4];
};

static_assert(sizeof(PackedSurface) == 20 && sizeof(PackedSkin) == 24);

struct PackedVertices {
    std::vector<PackedSurface> surface;
    std::vector<PackedSkin> skin;
};

// Writes `value` as a half float; false when it has no normal half float (or 0) of its exact value.
bool exact_half(float value, std::uint16_t& half);

// Returns `vertices` packed; empty when a value would change by it (the disc's colours are 128ths,
// its weights 256ths and its light slots small integers, which a half float holds).
PackedVertices pack_vertices(std::span<const Vertex> vertices);

}  // namespace openrac::scene
