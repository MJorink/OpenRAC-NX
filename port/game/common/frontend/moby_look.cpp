// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How each moby of a tick looks (moby_reader.h): its materials, blend, light and shadow.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <utility>

#include "common/log.h"
#include "frontend.h"
#include "game/common/frontend/moby_reader.h"
#include "game/common/moby_point_light.h"
#include "polaris/features/scene/moby_passes.h"
#include "polaris/features/scene/moby_pose.h"

namespace openrac::frontend {

namespace {

// Puts a mod's material on a moby's instance, render-only: its rgb multiplies the tint (0xFF a
// channel as it is), and the material goes to mesh.frag (platinum) by Instance::mod_material.
// Energy (interface 1.25) multiplies only its share of rgb (OPENRAC_MOBY_MATERIAL_ENERGY_BODY), which
// mesh.frag takes back out for its rim and glow packets; its level stays with the effects
// (energy_effects.h). Paint (interface 1.34) multiplies all of rgb, which mesh.frag lays over the
// texel's grey; its glow level goes with the material (scene::kModMaterialPaint + the level).
void apply_mod_material(scene::Instance& instance, const mods::MobyMaterial& material) {
    // 0xRRGGBB: a byte a channel, red highest.
    constexpr float kChannelMax = 255.0f;
    constexpr int kRedShift = 16;
    constexpr int kGreenShift = 8;
    constexpr std::uint32_t kByte = 0xFF;
    const std::uint32_t kind = OPENRAC_MOBY_MATERIAL_KIND(material.material);

    const float share =
        kind == OPENRAC_MOBY_MATERIAL_ENERGY ? OPENRAC_MOBY_MATERIAL_ENERGY_BODY : 1.0f;
    const auto channel = [&](int shift) {
        const float value = static_cast<float>((material.rgb >> shift) & kByte) / kChannelMax;
        return 1.0f - share + share * value;
    };
    instance.tint[0] *= channel(kRedShift);
    instance.tint[1] *= channel(kGreenShift);
    instance.tint[2] *= channel(0);
    instance.mod_material = static_cast<std::uint16_t>(kind);

    // Paint carries a glow level (bits 8-11) and an optional accent colour in its material word.
    if (kind == OPENRAC_MOBY_MATERIAL_PAINT) {
        constexpr int kLevelShift = 8;
        constexpr std::uint32_t kLevelMask = 0xF;
        constexpr int kAccentRedShift = 20;
        constexpr int kAccentGreenShift = 16;
        constexpr int kAccentBlueShift = 12;
        constexpr std::uint32_t kNibble = 0xF;
        const std::uint32_t level = (material.material >> kLevelShift) & kLevelMask;
        // An accent (1.38): each channel's nibble as a 0xRRGGBB top nibble, for paint_material.
        const bool accent = (material.material & OPENRAC_MOBY_MATERIAL_PAINT_ACCENT) != 0;

        const std::uint32_t accent_rgb =
            ((material.material >> kAccentRedShift & kNibble) << 20)
            | ((material.material >> kAccentGreenShift & kNibble) << 12)
            | ((material.material >> kAccentBlueShift & kNibble) << 4);
        instance.mod_material = scene::paint_material(level, accent, accent_rgb);
    }
}

// The mobys whose point lights are drawn: as many as the shader's moby_point_lights holds
// (mesh.vert).
constexpr std::size_t kPointLitMobys = 64;

}  // namespace

// How MobyProc blends it (ReRAC's MobyBlend, from the game's moby draw). Its vertex alpha is
// its alpha byte (+0x23) times its distance fade (GameProfile::moby_distance_fade: the last 16
// units of its draw distance) >> 7. Mode bit 0x200 (+0x34) adds it; Deadlocked's
// 0x2000 draws its depth, then its colour (GameProfile::moby_whole_mode); the fade below 0x80 or
// mode bit 8 blends it with the fading alpha test (blend 3: Z written from As 0x08, so a
// far moby comes in gradually instead of at once); else a vertex alpha below 0x80 blends it
// at that alpha (the explosions' flashes start at 0x20..0x40 and fade out; a fireball can
// be spawned below 0x80).
void MobyReader::blend(DrawnMoby& d) const {
    // Its record must be in memory.
    if (d.moby.address + 0x36 > m_ram.size()) {
        return;
    }

    // The alpha at which a menu's model shows whole: half of the game's full 0x80.
    constexpr unsigned kMenuFadeEnd = 0x40;
    const std::uint8_t* b = m_ram.data() + d.moby.address;
    const unsigned mode = b[0x34] | b[0x35] << 8;
    const unsigned fade = d.distance_fade.value_or(0x80);
    const unsigned alpha = (fade * b[0x23]) >> 7;

    // Its shine distance (+0x73, 0x18 for a class with metal packets, 32 for the Gadgetron
    // logo) for the metal pass, in the tie-only `lights` slot as -1 - distance (mesh.vert).
    if (const std::uint8_t shine = b[g->render.profile->moby_shine()]; shine != 0) {
        d.instance.lights = -1 - static_cast<int>(shine);
    }

    // Mode bit 0x200 adds it.
    if ((mode & 0x200) != 0) {
        d.instance.blend = 2;
        d.instance.tint[3] = static_cast<float>(alpha) / 128.0f;
    } else if ((mode & g->render.profile->moby_whole_mode()) != 0) {
        // Its nearest faces alone blend, at its alpha and its texture's, however full the alpha.
        d.instance.blend = 1;
        d.instance.tint[3] = static_cast<float>(alpha) / 128.0f;
        d.instance.fades_whole = alpha > 0;
    } else if (fade < 0x80 || (mode & 8) != 0) {
        // A distance fade or mode bit 8 blends it with the fading alpha test.
        d.instance.blend = 3;
        d.instance.tint[3] = static_cast<float>(alpha) / 128.0f;
    } else if (d.own_camera && g->render.profile->menu_glass(d.moby.class_id)) {
        // A menu's glass: its byte ends at 0x40, half full, where the parts around it are whole. It
        // fades in as fast as they do and stops at that half. The game colours its nearest faces
        // twice (menu_glass), so what is behind shows through both layers: a quarter of it.
        const float clear = 1.0f - static_cast<float>(std::min(alpha * 2, kMenuFadeEnd)) / 128.0f;

        d.instance.blend = scene::kBlendDepthFirst;
        d.instance.tint[3] = 1.0f - clear * clear;
    } else if (d.own_camera && alpha < kMenuFadeEnd) {
        // A menu's model (the vendor's item) fades in as one piece, in half the game's
        // time (render only: the game ramps the byte by 3 a tick, 43 ticks (measured), and
        // its byte is untouched). Fully clear, it lays no depth.
        d.instance.blend = 1;
        d.instance.tint[3] = static_cast<float>(alpha) / static_cast<float>(kMenuFadeEnd);
        d.instance.fades_whole = alpha > 0;
    } else if (alpha < 0x80 && !d.own_camera) {
        // A world moby below full alpha, blended at it.
        d.instance.blend = 1;
        d.instance.tint[3] = static_cast<float>(alpha) / 128.0f;
    } else if (g->render.profile->moby_covers_soft_texels(d.moby.class_id)) {
        // Its own later faces paint its soft texels over.
        d.instance.blend = scene::kBlendCovered;
    }

    // In the mode that lays its own depth first, at any alpha: a pane of glass at full alpha hides
    // the moby's own parts behind it.
    if ((mode & g->render.profile->moby_depth_first_mode()) != 0 && !d.own_camera
        && d.instance.blend != 2) {
        d.instance.blend = scene::kBlendDepthFirst;
    }
}

void MobyReader::light(DrawnMoby& d) {
    // Its light word (+0x38: set 0, set 1, the cross-fade) and ambient colour (+0x3C), as
    // MobyProc reads them to light it.
    if (!g->render.level.light_sets.empty() && d.moby.address + 0x100 <= m_ram.size()) {
        const std::uint8_t* b = m_ram.data() + d.moby.address;

        d.instance.moby_light =
            {static_cast<float>(b[0x38]),
             static_cast<float>(b[0x39]),
             static_cast<float>(b[0x3A]) / 256.0f,
             1.0f};
        // w: with mode bit 0x10, 1 + its glow word's RGB (+0x90 in Ratchet & Clank), which
        // MobyProc's glow list draws its glow packets in; 0 without (a 24-bit integer is exact
        // in a float).
        const std::uint32_t at = g->render.profile->moby_glow_word();

        const std::uint32_t glow =
            static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16);
        d.instance.moby_ambient =
            {b[0x3C] / 128.0f,
             b[0x3D] / 128.0f,
             b[0x3E] / 128.0f,
             (b[0x34] & 0x10) != 0 ? static_cast<float>(glow) + 1.0f : 0.0f};

        // Up to kPointLitMobys mobys near a point light take it.
        if (m_point_bank != 0 && m_point_lit.size() < kPointLitMobys) {
            // A moby with no point light near it takes none.
            if (const auto light = host::moby_point_light(
                    m_ram, m_point_bank, m_fixed_lights, d.moby.address, m_point_rules
                )) {
                m_point_lit.push_back(*light);
                d.instance.moby_light[0] += 256.0f * static_cast<float>(m_point_lit.size());
            }
        }
    }

    // Preserve explicit gameplay colour writes while that RGB is still
    // current. Countdown crates restore their saved colour between flashes;
    // once restored they automatically resume normal GI. No class whitelist.
    if (d.moby.address + 0x3F <= m_ram.size()) {
        const auto* b = m_ram.data() + d.moby.address;
        const unsigned colour = b[0x3C] | b[0x3D] << 8 | b[0x3E] << 16;

        // A colour the game's script wrote and still holds keeps it, marked by w -1.
        if (g->scripted_moby_colours.matches(g->loaded, d.moby.address, colour)) {
            d.instance.moby_light[3] = -1.0f;
        }
    }
}

void MobyReader::add_material(DrawnMoby& d) const {
    // A mod's material on it (interface 1.23), wherever it is drawn: the world or a target.
    if (const auto material = m_materials.find(d.moby.address); material != m_materials.end()) {
        apply_mod_material(d.instance, material->second);
    } else if (const auto by_class = m_class_materials.find(
                   {d.moby.class_id, d.own_camera ? OPENRAC_MODEL_MENU : OPENRAC_MODEL_WORLD}
               );
               by_class != m_class_materials.end()) {
        // Its class's (interface 1.34), when it has none of its own.
        apply_mod_material(d.instance, by_class->second);
    }
}

void MobyReader::mark_casters(DrawnMoby& d) const {
    const bool owned_by_hero = m_hero_rig.owns(d.moby.address);

    // Keep the body fallback for games without an attachment callback or during state transitions.
    d.instance.hero_shadow_anchor =
        m_hero_rig.anchors(d.moby.address, d.moby.class_id == 0 && !d.extra);
    d.instance.ship_shadow_anchor =
        m_ship_parts.front() != 0 && d.moby.address == m_ship_parts.front();
    d.instance.ship_shadow_part =
        m_ship_parts.front() != 0 && d.moby.address != 0
        && std::find(m_ship_parts.begin(), m_ship_parts.end(), d.moby.address)
               != m_ship_parts.end();
    d.instance.hero_shadow_caster =
        (owned_by_hero || d.instance.hero_shadow_anchor || d.instance.ship_shadow_part)
        && openrac_game_has_level(g->loaded) && d.instance.moby_light[3] < 1.5f
        && d.instance.tint[3] > 0;
    d.instance.gameplay_essential |=
        owned_by_hero || d.instance.hero_shadow_anchor || d.instance.ship_shadow_part;
    d.instance.hero = owned_by_hero || d.instance.hero_shadow_anchor;
}

scene::MobyShadowState MobyReader::shadow_state(
    const DrawnMoby& d, std::uint32_t directions
) const {
    const host::GameProfile& profile = *g->render.profile;

    // The shadow as the game's MobyProc casts it with the camera of `seen`.
    const auto cast_from = [&](const host::GameState& seen) {
        return profile.shadow_slab_on_up_axis()
                   ? scene::moby_shadow_state_on_axis(
                         m_ram, d.moby.address, directions, seen.view(), profile.moby_shadow_slab()
                     )
                   : scene::moby_shadow_state(m_ram, d.moby.address, directions, seen.view());
    };

    // One view.
    if (!m_per_view) {
        return cast_from(m_state);
    }

    scene::MobyShadowState strongest;

    // Split screen drawn in one capture: at the strongest fade of its views, as the moby
    // (fade_by_distance).
    for (std::uint32_t n = 0; n < renderer::kFrameViews; ++n) {
        // A view that does not draw the moby casts no shadow of it.
        if (((m_tested_views & d.drawn_views) >> n & 1u) == 0) {
            continue;
        }

        const auto cast = cast_from(*m_view_states[n]);

        // The first view with a shadow, or a view closer to it.
        if (cast.enabled && cast.scale > strongest.scale) {
            strongest = cast;
        }
    }

    return strongest;
}

void MobyReader::cast_shadow(const DrawnMoby& d) {
    // Each lit level moby casts its own shadow (moby_light w over 1.5 is UI); the hero's goes
    // here too only where the profile says so, else on its own below.
    if ((m_hero_in_sets || !d.instance.hero_shadow_anchor)
        && g->render.profile->shadow_directions() != 0 && openrac_game_has_level(g->loaded)
        && m_animate && !d.extra && d.instance.moby_light[3] < 1.5f && d.instance.tint[3] > 0.0f) {
        const auto directions = OPENRAC_DATA(g->render.profile->shadow_directions());

        const auto cast = shadow_state(d, directions);

        // A moby whose shadow is off this tick casts none.
        if (cast.enabled) {
            // A sleeping moby's shadow takes the pose it is drawn in.
            const auto keys =
                m_animate_sleeping ? g->sleeping_mobys.keys(m_ram, d.moby.address) : std::nullopt;
            auto capsules = scene::moby_shadows(
                m_ram, d.moby.address, d.moby.matrix, cast.scale, keys ? &*keys : nullptr
            );

            // Each 100 ticks, the shadow is logged.
            if (m_pass.debug && g->index % 100 == 0) {
                log::info(
                    "Moby shadow {:#x} class {}: {} proxies, slot {}, extrusion {:.2f} {:.2f} "
                    "{:.2f}, slab {:.3f}..{:.3f}, scale {:.3f}",
                    d.moby.address,
                    d.moby.class_id,
                    capsules.size(),
                    cast.direction_index,
                    cast.extrusion[0],
                    cast.extrusion[1],
                    cast.extrusion[2],
                    cast.heights[0],
                    cast.heights[1],
                    cast.scale
                );
            }

            // A moby with no shadow proxies adds no set.
            if (!capsules.empty()) {
                m_shadow_sets.push_back(
                    {d.moby.address, std::move(capsules), cast.extrusion, cast.heights}
                );
            }
        }
    }
}

void MobyReader::cast_hero_shadow(const DrawnMoby& d) {
    // Else the hero's anchor casts his shadow, with his props and interpolation.
    if (!m_hero_in_sets && g->render.profile->shadow_directions() != 0
        && openrac_game_has_level(g->loaded) && m_animate && d.instance.hero_shadow_anchor
        && d.instance.moby_light[3] < 1.5f && d.instance.tint[3] > 0.0f) {
        const auto directions = OPENRAC_DATA(g->render.profile->shadow_directions());

        m_shadow_state =
            scene::moby_shadow_state(m_ram, d.moby.address, directions, m_state.view());

        // The game draws the hero's shadow this tick.
        if (m_shadow_state.enabled) {
            m_shadows =
                scene::moby_shadows(m_ram, d.moby.address, d.moby.matrix, m_shadow_state.scale);
            m_shadow_moby = d.moby.address;
        }

        // Each 100 ticks, the hero's shadow is logged.
        if (m_pass.debug && g->index % 100 == 0) {
            log::info(
                "Hero shadow: {} proxies, slot {}, table {:#x}, "
                "extrusion {:.2f} {:.2f} {:.2f}, slab {:.3f}..{:.3f}, scale {:.3f}",
                m_shadows.size(),
                m_shadow_state.direction_index,
                directions,
                m_shadow_state.extrusion[0],
                m_shadow_state.extrusion[1],
                m_shadow_state.extrusion[2],
                m_shadow_state.heights[0],
                m_shadow_state.heights[1],
                m_shadow_state.scale
            );
        }
    }
}

void MobyReader::find_water_hands(const DrawnMoby& d) {
    // In rac1's level 1 with enhanced graphics, the hero's palms disturb the water (assumed:
    // joints 56 and 76).
    if (m_animate && d.instance.hero_shadow_anchor && g->render.game.starts_with("rac1-")
        && g->loaded == 1 && enhanced_graphics_available() && settings::get().enhanced_graphics
        && settings::get().modern_water) {
        const auto pose = scene::moby_pose_matrices(m_ram, d.moby.address);
        // Ratchet's two palm roots, identified by their finger children in the
        // extracted class-0 skeleton; joint 56 also carries the wrench attachment.
        // NOLINTNEXTLINE(readability-identifier-naming): in a rac1 branch, owned by P3-02
        constexpr std::array<unsigned, 2> palms{56, 76};

        // Each of the two palms.
        for (unsigned hand = 0; hand < palms.size(); ++hand) {
            // A skeleton with fewer joints has no such palm.
            if (palms[hand] >= pose.size()) {
                continue;
            }

            const auto& translation = pose[palms[hand]][3];

            const auto point = renderer::transform_point(
                d.moby.matrix,
                {translation[0] / 1024.f, translation[1] / 1024.f, translation[2] / 1024.f}
            );

            // A palm whose place is not finite is not used.
            if (std::all_of(point.begin(), point.end(), [](float value) {
                    return std::isfinite(value);
                })) {
                m_water_hands[hand] = point;
            }
        }
    }
}

}  // namespace openrac::frontend
