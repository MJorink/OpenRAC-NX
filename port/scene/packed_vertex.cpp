// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "scene/packed_vertex.h"

#include <algorithm>
#include <bit>

#include "scene/level.h"

namespace openrac::scene {

bool exact_half(float value, std::uint16_t& half) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = bits >> 16 & 0x8000;
    const std::uint32_t exponent = bits >> 23 & 0xFF;
    const std::uint32_t mantissa = bits & 0x7FFFFF;
    if ((bits & 0x7FFFFFFF) == 0) {
        half = static_cast<std::uint16_t>(sign);
        return true;
    }
    if (exponent < 113 || exponent > 142 || (mantissa & 0x1FFF) != 0) {
        return false;
    }
    half = static_cast<std::uint16_t>(sign | (exponent - 112) << 10 | mantissa >> 13);
    return true;
}

PackedVertices pack_vertices(std::span<const Vertex> vertices) {
    PackedVertices out;
    out.surface.reserve(vertices.size());
    out.skin.reserve(vertices.size());
    for (const Vertex& v : vertices) {
        PackedSurface surface{};
        PackedSkin skin{};
        std::ranges::copy(v.uv, surface.uv);
        std::ranges::copy(v.normal, skin.normal);
        std::ranges::copy(v.joints, skin.joints);
        bool exact = exact_half(v.light_slot, surface.light_slot);
        for (int k = 0; k < 4; ++k) {
            exact = exact_half(v.colour[k], surface.colour[k]) && exact;
            exact = exact_half(v.weights[k], skin.weights[k]) && exact;
        }
        if (!exact) {
            return {};
        }
        out.surface.push_back(surface);
        out.skin.push_back(skin);
    }
    return out;
}

}  // namespace openrac::scene
