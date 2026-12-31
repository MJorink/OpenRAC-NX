// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Weather captured as a single world effect. Only diagnostics and photo edits need individual
// quads after the game thread has packed the two endpoints.

#pragma once

#include <cstddef>
#include <span>

#include "polaris/core/renderer.h"

struct openrac_weather_flake;

namespace openrac::frontend {

struct SplitMotion;

// Packs a nonempty run of flakes into the draw carrying their shared state.
void capture_weather(renderer::EffectQuad& draw, std::span<const openrac_weather_flake> flakes);

// Enables motion only for adjacent captures of the same view. An empty previous list drops it.
void follow_weather(
    std::span<renderer::EffectQuad> draws,
    std::span<const renderer::EffectQuad> previous,
    const SplitMotion* views
);

// Returns the number of quads represented by one entry in the draw list.
inline std::size_t quad_count(const renderer::EffectQuad& draw) {
    // Each flake is still a quad in the diagnostics.
    return draw.weather ? draw.weather->flakes.size() : 1;
}

// Counts logical quads without visiting any particles.
inline std::size_t effect_count(std::span<const renderer::EffectQuad> draws) {
    std::size_t count = 0;

    // Count a whole field without unpacking its corners.
    for (const auto& draw : draws) {
        count += quad_count(draw);
    }

    return count;
}

// Returns one flake as drawn at fraction `alpha`, including the current colour at both endpoints.
inline renderer::EffectQuad weather_quad(
    const renderer::EffectQuad& draw, std::size_t index, float alpha
) {
    renderer::EffectQuad quad = draw;
    const auto& flake = draw.weather->flakes[index];

    quad.weather.reset();

    // The fourth component stays one as supplied by the game.
    for (std::size_t n = 0; n < flake.size(); ++n) {
        const renderer::WeatherVertex& vertex = flake[n];

        quad.rgba[n] = vertex.rgba;

        // World coordinates follow the shader before projection.
        for (std::size_t axis = 0; axis < vertex.current.size(); ++axis) {
            const float from = vertex.previous[axis];
            const float to = vertex.current[axis];

            // Keep the endpoint exact, as in effect.vert.
            quad.corner[n][axis] =
                draw.weather_follows && alpha < 1.0f ? from + (to - from) * alpha : to;
        }
    }

    return quad;
}

}  // namespace openrac::frontend
