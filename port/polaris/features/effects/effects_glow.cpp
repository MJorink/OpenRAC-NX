// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// EffectRenderer::mark_glow: the strips and quads that write the frame's alpha, drawn again into it
// alone by how far they are above 0x80 (docs/port/SCREEN_EFFECTS.md, The marked glow).

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "common/log.h"
#include "polaris/core/frame/raster_pass.h"
#include "polaris/features/direct/direct.h"
#include "polaris/features/effects/effect_state.h"
#include "polaris/features/effects/effects.h"
#include "polaris/gpu/device.h"
#include "polaris/gpu/draw_state.h"
#include "polaris/gpu/slots.h"
#include "polaris/gpu/submit.h"
#include "polaris/gpu/target.h"
#include "polaris/gpu/texture.h"
#include "renderer_shaders.h"

namespace openrac::renderer {
namespace {

// The least vertex alpha that can glow: times a texture's 0xFF it is just under 0x80.
constexpr std::uint32_t kLeastAlpha = 0x41;

// Whether any draw of `state` writes the target's alpha.
bool writes_alpha(const EffectPasses& passes) {
    return std::any_of(
        passes.pass.begin(), passes.pass.begin() + passes.count, [](const EffectPass& pass) {
            return (pass.colour_writes & kWriteAlpha) != 0;
        }
    );
}

// Whether a vertex colour can glow.
bool bright(std::uint32_t rgba) {
    return (rgba >> 24) >= kLeastAlpha;
}

}  // namespace

bool EffectRenderer::build_glow_shader() {
    // Built once, by the first effect that may glow.
    if (m_glow_shader.id() != 0 || m_glow_tried) {
        return m_glow_shader.id() != 0;
    }

    std::string error;

    m_glow_tried = true;

    // Without it the effects add no glow.
    if (!m_glow_shader
             .build("effect glow marks", shaders::effect_vert, shaders::effect_glow_frag, error)) {
        log::warn("effects add no glow: {}", error);
        m_glow_shader.release();
        return false;
    }

    return true;
}

void EffectRenderer::add_glow_mark(const GlowMark& mark, const EffectPasses& passes) {
    // With two passes the first mark must finish both before the next can write alpha.
    if (!m_glow_marks.empty() && passes.count == 1) {
        GlowMark& last = m_glow_marks.back();

        // Quads have a different near cut and can start a separate stream. Weather has its own.
        if (last.weather == 0 && last.quad == mark.quad && last.first + last.count == mark.first
            && last.texture == mark.texture && last.untextured == mark.untextured
            && *last.state == *mark.state) {
            last.count += mark.count;
            return;
        }
    }

    m_glow_marks.push_back(mark);
}

void EffectRenderer::collect_glow_strips(
    const FrameInput& input, const RenderState& state, std::span<const TextureHandle> images
) {
    std::size_t index = 0;
    int offset = 0;

    // The strips this part draws.
    for (const EffectStrip& strip : input.strips) {
        // The colour pass has one count for each accepted strip, including empty cuts.
        if (!accepts(strip, input)) {
            continue;
        }

        int first = offset;
        int count = 0;

        // Even strips that leave alpha alone take space in the colour stream.
        if (!m_glow_strip_counts.empty()) {
            count = m_glow_strip_counts[index++];
            offset += count;
        }

        // A copy of the frame has no alpha of its own.
        if (strip.frame_copy || (strip.state.colour_writes & kWriteAlpha) == 0) {
            continue;
        }

        const auto corners = input.strip_vertices.subspan(strip.first, strip.count);
        const EffectPasses passes = glow_passes(strip.state);

        // Most strips leave the frame's alpha, or are too faint.
        if (!writes_alpha(passes) || std::ranges::none_of(corners, bright, &EffectVertex::rgba)) {
            continue;
        }

        const bool pictured = strip.image != 0 && strip.image <= images.size();
        // Untextured strips only use their vertex colours.
        const TextureHandle image = !strip.untextured && pictured ? images[strip.image - 1] : 0;

        // A texture that is not there leaves the draw out, as in the colour pass.
        if (!strip.untextured && image == 0) {
            continue;
        }

        // Standalone marks and resident meshes need their own geometry.
        if (m_glow_strip_counts.empty()) {
            first = static_cast<int>(m_vertices.size());
            append_strip_triangles(strip, input, state);
            count = static_cast<int>(m_vertices.size()) - first;
        }

        // A strip wholly cut away has no vertices to read.
        if (count != 0) {
            add_glow_mark({&strip.state, {image}, strip.untextured, false, first, count}, passes);
        }
    }
}

std::size_t EffectRenderer::collect_glow(const FrameInput& input, RenderState& state) {
    m_vertices.clear();
    m_glow_marks.clear();
    m_glow_weather.clear();

    // Only the renderer's world glow follows this view's colour pass.
    if (!state.glow_marks) {
        m_glow_strip_counts.clear();
    }

    const std::vector<TextureHandle> images = image_textures(input, state);

    collect_glow_strips(input, state, images);
    // The colour stream contains the strips first. Glow quads use the original, uncut corners.
    const std::size_t shared = m_glow_strip_counts.empty() ? 0 : m_glow_marks.size();

    m_glow_strip_counts.clear();

    // Neither liquids nor sky can own a world quad.
    if (m_part != EffectPart::Liquids && m_part != EffectPart::Sky) {
        collect_glow_quads(input, state, images);
    }

    return shared;
}

void EffectRenderer::collect_glow_quads(
    const FrameInput& input, RenderState& state, std::span<const TextureHandle> images
) {
    Placement last;

    // The quads this part draws; the sky's never glow.
    for (const EffectQuad& quad : input.effects) {
        // A single bright flake needs the draw. The shader leaves fainter ones out of the mark.
        const bool faint = quad.weather ? quad.weather->max_alpha < kLeastAlpha
                                        : std::ranges::none_of(quad.rgba, bright);

        // Skip materials that cannot write alpha before planning their passes.
        if (quad.sky || quad.frame_copy || (quad.state.colour_writes & kWriteAlpha) == 0
            || !draws(quad, input) || faint) {
            continue;
        }

        const EffectPasses passes = glow_passes(quad.state);

        // The alpha test can leave only colour or depth writes.
        if (!writes_alpha(passes)) {
            continue;
        }

        const EffectTexture texture = quad_texture(quad, images, state, last);

        // The colour pass also leaves out a missing texture.
        if (!quad.untextured && texture == EffectTexture{}) {
            continue;
        }

        add_glow_quad(quad, texture, passes, state, input.weather_alpha);
    }
}

void EffectRenderer::add_glow_quad(
    const EffectQuad& quad,
    EffectTexture texture,
    const EffectPasses& passes,
    const RenderState& state,
    float alpha
) {
    const float scale = state.target.picture_scale_x;

    // A standalone mark may be the first use of this picture.
    if (quad.weather) {
        const auto& draw =
            m_glow_weather.emplace_back(prepare_weather(quad, texture, scale, alpha));
        m_glow_marks.push_back(
            {&quad.state, texture, quad.untextured, true, 0, draw.indices, m_glow_weather.size()}
        );
        return;
    }

    const int first = static_cast<int>(m_vertices.size());
    // Glow cuts the original two triangles in the shader, even if colour used a clipped piece.
    const auto corners = quad_corners(quad, texture, scale);
    std::array<Vertex, 4> piece{};

    std::ranges::transform(corners, piece.begin(), vertex_of);
    append_quad_triangles(piece);

    const int count = static_cast<int>(m_vertices.size()) - first;

    add_glow_mark({&quad.state, texture, quad.untextured, true, first, count}, passes);
}

EffectPasses EffectRenderer::glow_passes(const EffectState& state) {
    return effect_passes(state.alpha_test, false, state.colour_writes, true);
}

void EffectRenderer::draw_glow_mark(const GlowMark& mark, RenderState& state) {
    const EffectGpuState wanted = effect_gpu_state(*mark.state);
    const Shader& shader = m_glow_shader;
    float scale = 0.5f;

    // Its texture, sampled as the colour pass samples it.
    if (!mark.untextured) {
        const bool drawn = mark.texture.drawn != 0;
        const unsigned texture =
            drawn ? mark.texture.drawn : state.textures.gpu_texture(mark.texture.image);
        const auto wrap = [drawn](bool repeat) {
            return repeat && !drawn ? gpu::Wrap::Repeat : gpu::Wrap::Clamp;
        };

        gpu::use_texture(0, texture);
        gpu::set_wrap(texture, wrap(wanted.repeat_s), wrap(wanted.repeat_t));

        // A picture of the pool in the material's filter.
        if (!drawn) {
            const bool chain = wanted.mipmap && state.textures.has_mipmaps(mark.texture.image);
            const bool linear = wanted.min_filter == gpu::Filter::Linear;

            gpu::set_filter(texture, wanted.mag_filter, minify_filter(chain, linear));
            scale =
                state.textures.alpha_scale(mark.texture.image) == AlphaScale::Full ? 0.5f : 1.0f;
        }
    }

    shader.set("textured", mark.untextured ? 0 : 1);
    shader.set("tcc", wanted.tcc);
    shader.set("tfx", wanted.tfx);
    shader.set("tex_alpha_scale", scale);
    shader.set("alpha_ref", static_cast<float>(mark.state->alpha_test.reference));
    shader.set("near_cut", mark.quad ? 1 : 0);

    const EffectPasses passes = glow_passes(*mark.state);

    // Each draw of the material that writes the alpha.
    for (std::size_t i = 0; i < passes.count; ++i) {
        const EffectPass& pass = passes.pass[i];

        // The others leave the frame's alpha.
        if ((pass.colour_writes & kWriteAlpha) == 0) {
            continue;
        }

        shader.set("alpha_test", pass.alpha_test);
        shader.set("alpha_keep_failing", pass.keep_failing ? 1 : 0);
        gpu::set_draw_state({.channels = gpu::kAlpha, .depth = wanted.depth, .may_wait = true});
        // Weather keeps its own indexed stream. Later private marks read the expanded stream.
        if (mark.weather != 0) {
            const WeatherDraw& draw = m_glow_weather[mark.weather - 1];

            draw.bind(shader, static_cast<float>(kLeastAlpha));
            gpu::draw_indices(0, mark.count);
            draw.unbind(shader, m_glow_inputs.id());
        } else {
            gpu::draw_vertices(gpu::Topology::Triangles, mark.first, mark.count);
        }
        ++state.stats.draw_calls;
        state.stats.triangles += static_cast<std::uint64_t>(mark.count / 3);
    }
}

std::vector<RasterTexture> EffectRenderer::glow_textures(RenderState& state) const {
    std::vector<RasterTexture> textures;

    // What the draws sample, each once.
    for (const GlowMark& mark : m_glow_marks) {
        RasterTexture texture{mark.texture.drawn};

        // A picture of the pool, made if it is not there yet.
        if (mark.texture.image != 0) {
            const auto [name, mips] = state.textures.prepare_draw_texture(mark.texture.image);

            texture = {name, mips};
        }

        // An untextured one samples nothing.
        if (texture.name != 0
            && std::ranges::find(textures, texture.name, &RasterTexture::name) == textures.end()) {
            textures.push_back(texture);
        }
    }

    return textures;
}

void EffectRenderer::draw_glow(const FrameInput& input, RenderState& state, std::size_t shared) {
    const bool clamp = !input.depth_clamp && gpu::limits().depth_clamp;

    gpu::set_target(state.target);

    // As the colour pass (DrawPass::begin): nothing is cut at the far plane.
    if (clamp) {
        gpu::set_depth_clamp(true);
    }

    m_glow_shader.use();
    m_glow_shader.set("view_projection", multiply(input.camera.projection, input.camera.view));
    m_glow_shader.set("view", input.camera.view);

    // In the order the game drew them: the last to write a pixel's alpha has it.
    for (std::size_t n = 0; n < m_glow_marks.size(); ++n) {
        // The first private mark switches away from the colour stream.
        if (n == shared) {
            gpu::use_inputs(m_glow_inputs.id());
        } else if (n == 0) {
            // The colour stream starts at the first strip.
            gpu::use_inputs(m_inputs.id());
        }

        draw_glow_mark(m_glow_marks[n], state);
    }

    // As it was before.
    if (clamp) {
        gpu::set_depth_clamp(false);
    }
}

void EffectRenderer::mark_glow(const FrameInput& input, RenderState& state) {
    const std::size_t shared = collect_glow(input, state);

    // Most frames have few, and most parts none.
    if (m_glow_marks.empty() || !build_glow_shader()) {
        return;
    }

    // Only declare buffers that have vertices. An empty buffer would skip the entire pass.
    auto& geometry = m_quad_geometry;

    geometry.clear();

    // Only the fields use the shared quad index buffer.
    for (const WeatherDraw& draw : m_glow_weather) {
        geometry.push_back(draw.vertices);
    }

    // The same index buffer serves all fields in this view.
    if (!geometry.empty()) {
        geometry.push_back({m_quad_indices.id(), m_quad_indices.size()});
    }

    // The colour stream stays unchanged through this view's glow pass.
    if (shared != 0) {
        geometry.push_back({m_stream.id(), m_stream.size()});
    }

    // Only the marks without a colour range need a second upload.
    if (!m_vertices.empty()) {
        m_glow_stream.write(gpu::bytes_of(m_vertices), gpu::Usage::Stream);
        geometry.push_back({m_glow_stream.id(), m_glow_stream.size()});

        // The inputs are made with the buffer.
        if (m_glow_inputs.id() == 0) {
            make_inputs(m_glow_inputs, m_glow_stream);
        }
    }

    const std::vector<RasterTexture> textures = glow_textures(state);

    // The raster pass records both ranges synchronously on the render thread.
    raster_pass(
        "effect glow marks",
        state.target,
        {geometry, textures, ColourAttachments::ColourDepthRead},
        [this, &input, &state, shared] { draw_glow(input, state, shared); }
    );
}

}  // namespace openrac::renderer
