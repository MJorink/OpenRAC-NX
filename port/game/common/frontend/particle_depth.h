// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The depth particles write where a game lets them (GameProfile::particles_write_depth): which of
// them can, and the state and order they are drawn in then. CPU only.

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>

#include "polaris/features/effects/effect_state.h"

namespace openrac::frontend::particle_depth {

// The alpha a pixel needs to write its depth, TEST_1's AREF: 0x80 is opaque.
inline constexpr std::uint32_t kOpaque = 0x80;

// The step of depth `z12` (1/4096 units) a particle is sorted by: a quarter of a unit.
constexpr int step(int z12) {
    return z12 >> 10;
}

// Whether a textured particle of vertex alpha `vertex` has a pixel that writes its depth, with
// `texture` the highest alpha of its texture: the chip's modulated alpha is (Av * At) >> 7.
constexpr bool writes(std::uint32_t vertex, std::uint32_t texture) {
    return (vertex * texture) >> 7 >= kOpaque;
}

// Returns the highest alpha of `texels` with the colours of `palette` (R in the low byte).
inline std::uint8_t highest_alpha(
    std::span<const std::uint8_t> texels, std::span<const std::uint32_t> palette
) {
    std::uint32_t highest = 0;

    // Only the colours a texel uses count.
    for (const std::uint8_t texel : texels) {
        // A colour past a short palette is none.
        if (texel < palette.size()) {
            highest = std::max(highest, palette[texel] >> 24);
        }
    }

    return static_cast<std::uint8_t>(highest);
}

// Sets TEST_1 0x5380B on `state`: a pixel of alpha 0x80 or more writes colour, alpha and depth,
// any other colour only.
inline void set_test(renderer::EffectState& state) {
    state.alpha_test =
        {renderer::Compare::GreaterEqual,
         static_cast<std::uint8_t>(kOpaque),
         renderer::FailWrites::Rgb};
    state.depth_write = true;
}

}  // namespace openrac::frontend::particle_depth
