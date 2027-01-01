// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// LevelScene::mark_glow: the surfaces whose textures go above alpha 0x80 (the lights of a suit, a
// weapon, a lamp), and the blended mobys above it, drawn again into the frame's alpha alone
// (docs/port/SCREEN_EFFECTS.md, The marked glow).

#include <algorithm>
#include <string>
#include <vector>

#include "common/log.h"
#include "polaris/core/frame/raster_pass.h"
#include "polaris/features/scene/level_layer_internal.h"
#include "polaris/features/scene/level_renderer.h"
#include "polaris/features/scene/level_renderer_internal.h"
#include "polaris/gpu/draw_state.h"
#include "polaris/gpu/submit.h"
#include "polaris/gpu/texture.h"
#include "scene_shaders.h"

namespace openrac::scene {

using renderer::gpu::Compare;
using namespace render_detail;

namespace {

// How the marks go into the target: its alpha alone, where the world is not nearer.
constexpr renderer::gpu::DrawState kMark{
    .channels = renderer::gpu::kAlpha, .depth = Compare::GreaterEqual, .may_wait = true
};

// Adds `texture` to a pass's list once.
void add_texture(
    std::vector<renderer::RasterTexture>& textures,
    renderer::TextureHandle texture,
    renderer::TexturePool& pool
) {
    const auto [name, mips] = pool.prepare_draw_texture(texture);

    // Each is listed once.
    if (std::ranges::find(textures, name, &renderer::RasterTexture::name) == textures.end()) {
        textures.push_back({name, mips});
    }
}

}  // namespace

bool LevelScene::build_glow_shader() {
    // Built once, by the first frame that glows.
    if (m_glow_tried) {
        return m_glow_marks.id() != 0;
    }

    std::string error;

    m_glow_tried = true;

    // Without it the world adds no glow.
    if (!m_glow_marks.build(
            "world glow marks",
            deformation_vertex(shaders::mesh_depth_vert),
            shaders::glow_marks_frag,
            error
        )) {
        log::warn("the world adds no glow: {}", error);
        m_glow_marks.release();
        return false;
    }

    return true;
}

renderer::TextureHandle LevelScene::glow_texture(const Material& material) const {
    // Untextured, or its texture's alpha stays at 0x80.
    if (material.image < 0 || static_cast<std::size_t>(material.image) >= m_glow_textures.size()) {
        return 0;
    }

    return m_glow_textures[static_cast<std::size_t>(material.image)];
}

bool LevelScene::glows(const DrawGroup& group, const Primitive& primitive) const {
    const Material& material = m_materials[static_cast<std::size_t>(primitive.material)];

    // A chrome overlay lies on a surface that is marked itself.
    if (material.metal || !colour_material_visible(primitive, material, group.model, false)) {
        return false;
    }

    // Its texture goes above 0x80, or its instances do (a hologram).
    return glow_texture(material) != 0 || (group.blend != 0 && group.tint_alpha[1] > 1.0f);
}

void LevelScene::mark_glow(
    Layer layer, const renderer::FrameInput& input, renderer::RenderState& state
) {
    const auto& groups = m_groups[static_cast<std::size_t>(layer)];

    const bool any = std::ranges::any_of(groups, [&](const DrawGroup& group) {
        const auto& primitives = m_models[group.model].primitives;

        return group.count != 0 && group.blend != 6
               && std::ranges::any_of(primitives, [&](const Primitive& primitive) {
                      return glows(group, primitive);
                  });
    });

    // Most layers have nothing that glows.
    if (!any || !build_glow_shader()) {
        return;
    }

    // Culled and placed as the depth prepass is.
    state.depth_prepass = true;
    draw_layer(layer, input, state);
    state.depth_prepass = false;
}

void LevelScene::draw_glow_marks(const LayerColourDraw& draw) {
    const auto index = static_cast<std::size_t>(draw.layer);

    const renderer::RasterInputs reads =
        classic_colour_inputs(draw.layer, draw.state, draw.view, draw.inspection);
    std::vector<renderer::RasterTexture> textures(reads.textures.begin(), reads.textures.end());

    // What the marks sample: the alphas above 0x80, or the texture itself.
    for (const DrawGroup& group : m_groups[index]) {
        for (const Primitive& primitive : m_models[group.model].primitives) {
            // Left out below too.
            if (!glows(group, primitive)) {
                continue;
            }

            const Material& material = m_materials[static_cast<std::size_t>(primitive.material)];
            const renderer::TextureHandle marks = glow_texture(material);
            const renderer::TextureHandle own =
                material.image >= 0 ? m_textures[static_cast<std::size_t>(material.image)]
                                    : m_white;

            add_texture(textures, marks != 0 ? marks : own, draw.state.textures);
        }
    }

    renderer::raster_pass(
        "world glow marks",
        draw.state.target,
        {reads.geometry, textures, renderer::ColourAttachments::ColourDepthRead},
        [&] {
            VisibleLayer drawn{
                .draw = draw,
                .groups = m_groups[index],
                .visible = m_colour_visible[index],
            };

            drawn.mobys = draw.layer == Layer::Mobys;
            begin_visible_layer(drawn);
            use_visible_shader(drawn, m_glow_marks, false, false);
            drawn.program = &m_glow_marks;

            // Each group with anything that glows.
            for (std::size_t i = 0; i < drawn.groups.size(); ++i) {
                draw_glow_group(drawn, i);
            }

            finish_visible_layer(drawn);
        }
    );
}

void LevelScene::draw_glow_group(VisibleLayer& drawn, std::size_t index) {
    VisibleGroup group{.g = drawn.groups[index], .gi = index};
    VisibleStep step;
    const DrawGroup& g = group.g;
    const auto& own = m_models[g.model].primitives;

    // The model as it lies, not its copy in material order.
    step.pass = kMobyTranslucent;
    step.effects = g.blend != 0;

    // Nothing of it glows, or none of its instances is in view.
    if (std::ranges::none_of(own, [&](const Primitive& p) { return glows(g, p); })
        || !admits_visible_group(drawn, step, group)) {
        return;
    }

    const renderer::Shader& program = *drawn.program;

    // Its place, as the depth prepass has it.
    if (m_lighting) {
        m_lighting->bind_deformation(program, g.floats_on_water);
    }

    const bool scrolled = drawn.mobys && g.model < m_uv_scroll.size();

    program.set(
        "class_uv_scroll",
        scrolled ? m_uv_scroll[g.model][0] : 0.0f,
        scrolled ? m_uv_scroll[g.model][1] : 0.0f
    );
    renderer::gpu::use_inputs(group_inputs(group));
    group.batch = group_batch(drawn, group);
    renderer::gpu::set_draw_state(kMark);

    // Each of its primitives that glows, as the group draws them.
    for (const Primitive& p : *group_primitives(drawn, step, group)) {
        // The others leave the frame's alpha at 0x80.
        if (!glows(g, p)) {
            continue;
        }

        const Material& material = m_materials[static_cast<std::size_t>(p.material)];
        const renderer::TextureHandle marks = glow_texture(material);
        const renderer::TextureHandle image =
            material.image >= 0 ? m_textures[static_cast<std::size_t>(material.image)] : m_white;
        const unsigned texture = drawn.draw.state.textures.gpu_texture(marks != 0 ? marks : image);
        const auto wrap = [](bool clamped) {
            return clamped ? renderer::gpu::Wrap::Clamp : renderer::gpu::Wrap::Repeat;
        };

        renderer::gpu::use_texture(0, texture);
        renderer::gpu::set_wrap(texture, wrap(material.clamp_s), wrap(material.clamp_t));
        program.set("raw_alpha", marks != 0 ? 1 : 0);
        program.set("material_colour", 1.0f, 1.0f, 1.0f, material.colour[3]);
        submit_run(drawn, group, p.first_index, p.index_count);
        ++drawn.draw.state.stats.draw_calls;
    }

    // The level's index buffer again after a compact stream.
    if (group.compact_indices) {
        renderer::gpu::use_indices(m_indices.id());
    }
}

}  // namespace openrac::scene
