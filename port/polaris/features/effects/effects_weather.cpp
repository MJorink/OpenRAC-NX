// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// EffectRenderer's weather streams (effects.h). The regular quad index buffer supplies the two
// triangles. Colour and glow read the same vertices, even across frames of a held picture.

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>

#include "polaris/features/effects/effects.h"
#include "polaris/gpu/buffer.h"
#include "polaris/gpu/vertex_inputs.h"

namespace openrac::renderer {

void EffectRenderer::WeatherDraw::bind(const Shader& shader, float minimum) const {
    gpu::use_inputs(inputs);
    shader.set("weather_motion", 1.0f, alpha, minimum);
    shader.set("weather_crop", crop);
}

void EffectRenderer::WeatherDraw::unbind(const Shader& shader, unsigned restore) const {
    shader.set("weather_motion", 0.0f, 0.0f, 0.0f);
    gpu::use_inputs(restore);
}

EffectRenderer::WeatherDraw EffectRenderer::prepare_weather(
    const EffectQuad& quad, EffectTexture texture, float scale, float alpha
) {
    // Position, preceding position in the ST slot, and the current colour (effect.vert).
    static constexpr std::array kFields{
        gpu::VertexField{0, gpu::VertexFormat::Float3, offsetof(WeatherVertex, current)},
        gpu::VertexField{1, gpu::VertexFormat::Float3, offsetof(WeatherVertex, previous)},
        gpu::VertexField{2, gpu::VertexFormat::UnitByte4, offsetof(WeatherVertex, rgba)},
    };
    const auto& batch = quad.weather;

    // The render thread compares captures, including views drawn in a different order this frame.
    auto stream = std::ranges::find_if(m_weather, [&batch](const WeatherStream& slot) {
        return slot.source.lock() == batch;
    });
    const bool upload = stream == m_weather.end();

    // A new capture takes a retired buffer. Its weak reference survives address reuse and restores.
    if (upload) {
        // The render thread reuses only buffers whose capture has no remaining owner.
        stream = std::ranges::find_if(m_weather, [](const WeatherStream& slot) {
            return slot.source.expired();
        });

        // Another split view can still need all previous buffers.
        if (stream == m_weather.end()) {
            m_weather.emplace_back();
            stream = std::prev(m_weather.end());
        }

        reserve_quad_indices(batch->flakes.size());
        stream->vertices.write(gpu::bytes_of(batch->flakes), gpu::Usage::Static);

        // The stream and the shared index buffer keep their names across writes.
        if (!stream->inputs.id()) {
            const gpu::VertexStream vertices{
                .buffer = stream->vertices.id(), .layout = {kFields, sizeof(WeatherVertex)}
            };
            stream->inputs.make({&vertices, 1}, m_quad_indices.id());
        }

        stream->source = batch;
    }

    const auto corners = quad_corners(quad, texture, scale);

    // Six indices per flake. A cut draws the current endpoint even between ticks.
    return {
        {stream->vertices.id(), stream->vertices.size()},
        stream->inputs.id(),
        static_cast<int>(batch->flakes.size() * 6),
        quad.weather_follows ? alpha : 1.0f,
        upload,
        {corners.front().s, corners.front().t, corners.back().s, corners.back().t}
    };
}

}  // namespace openrac::renderer
