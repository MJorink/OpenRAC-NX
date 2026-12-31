// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// EffectRenderer's graph recording: scene snapshots, ordered colour and retained draw metadata.
#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>

#include "polaris/core/frame/colour_graph.h"
#include "polaris/core/frame/surface_chain.h"
#include "polaris/features/effects/effects.h"

namespace openrac::renderer {
// ---- Snapshot and colour ----

Result<void> EffectRenderer::record_colour(const FrameInput& input, RenderState& state) {
    // Unknown providers keep the original bucket boundary and immediate preparation.
    if (!prepares_colour_chain()) {
        return BucketRenderer::record_colour(input, state);
    }

    // Effect preparation failures follow the same Result boundary as ordinary colour declarations.
    try {
        render(input, state);
        return {};
    } catch (const std::exception& error) {
        return unexpected(Error{error.what()});
    } catch (...) {
        return unexpected(Error{"unknown effect colour preparation failure"});
    }
}

void EffectRenderer::record_draws(
    const FrameInput& input,
    RenderState& state,
    const std::shared_ptr<const PreparedEffects>& prepared,
    bool shared
) {
    EffectDrawInputs draw_inputs{state.target, {}, 0};

    // Empty replacement meshes suppress their original strip without sampling the scene.
    if (m_material
        && std::any_of(prepared->meshes.begin(), prepared->meshes.end(), [](const auto& mesh) {
               return mesh && mesh->draws != 0;
           })) {
        draw_inputs.scene =
            m_material->prepare_scene(input, draw_inputs.target, state.pre_particle_colour_texture);
    }

    // Draws one step of the pass, in a colour pass of its own when the inputs are shared.
    const auto draw = [&](DrawStep step) {
        // Local passes retain the order of callbacks that prepare their own material state.
        if (!shared) {
            draw_prepared(input, state, *prepared, draw_inputs, false, step);
            return;
        }

        const std::array reads{
            RasterTexture{draw_inputs.frame_copy, 1, "game effect frame copy"},
            RasterTexture{draw_inputs.scene.colour, 1, "effect background colour"},
            RasterTexture{draw_inputs.scene.depth, 1, "effect background depth"}
        };

        const auto drawn = colour_pass(
            name() + " colour",
            draw_inputs.target,
            [this, &input, &state, prepared, draw_inputs, step] {
                draw_prepared(input, state, *prepared, draw_inputs, true, step);
            },
            ColourAttachments::ColourDepth,
            {.recording = ColourRecording::Ordered, .raster_textures = reads}
        );

        // Invalid snapshot dependencies reject the scope before any copy or draw executes.
        if (!drawn) {
            throw std::runtime_error(drawn.error().message);
        }
    };

    // Only quads sample the game's frame copy: it holds the strips, which are drawn first (the
    // Thermanator's haze over Notak's ice, which had none in it).
    if (!prepared->strips_copy && !prepared->strip_counts.empty() && prepared->quads_copy) {
        draw(DrawStep::Strips);
        draw_inputs.frame_copy = snapshot_frame_copy(draw_inputs.target);
        draw(DrawStep::Quads);
        return;
    }

    // The game's frame copy, made natively: the target as drawn so far, before the strips
    // that sample it (EffectStrip::frame_copy).
    if (prepared->strips_copy || prepared->quads_copy) {
        draw_inputs.frame_copy = snapshot_frame_copy(draw_inputs.target);
    }

    draw(DrawStep::All);
}

void EffectRenderer::record_colour(
    const FrameInput& input,
    RenderState& state,
    const std::shared_ptr<const PreparedEffects>& prepared
) {
    // Known providers retain simulation and geometry setup outside this snapshot/draw scope.
    const bool shared = !m_material || m_material->prepares_colour_chain();

    // The enclosing render call owns draw metadata and frame state through synchronous execution.
    const auto record = [this, &input, &state, prepared, shared] {
        record_draws(input, state, prepared, shared);
    };

    // The same recording callback serves the original and shared execution paths.
    if (!shared || collecting_surface_chain()) {
        record();
        return;
    }

    const auto result = run_surface_chain(record);

    // Failed preparation cannot silently leave an incomplete effects pass.
    if (!result) {
        throw std::runtime_error(result.error().message);
    }
}

}  // namespace openrac::renderer
