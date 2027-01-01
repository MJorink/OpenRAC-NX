// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What a frame drawn between two of the game's pictures shows of the effect strips whose game says
// where they were, part way from the last picture's place to the new one's. Arithmetic on what it
// is given; scene_effects.cpp gives it the kept scene. A split screen's views, and what the game
// does not say, are SplitMotion's (split_motion.h).
#pragma once

#include <span>

#include "polaris/core/math.h"
#include "polaris/core/renderer.h"

namespace openrac::frontend {

// Puts each of `vertices` `t` of the way (0 to 1) from its place in the last picture, `before`, to
// its own. Both have one entry a vertex.
void move_vertices(
    std::span<renderer::EffectVertex> vertices, std::span<const renderer::Vec3> before, float t
);

// Does the same with the place of a projected picture on each of `vertices`; `before` has their S, T
// and Q in the last picture.
void slide_picture(
    std::span<renderer::EffectVertex> vertices, std::span<const renderer::Vec3> before, float t
);

}  // namespace openrac::frontend
