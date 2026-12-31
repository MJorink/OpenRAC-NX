// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Binds captured effect geometry (scene_frame_internal.h) using owned scene history.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/env.h"
#include "game/common/frontend/camera_strips.h"
#include "game/common/frontend/effect_attachment.h"
#include "game/common/frontend/geometry.h"
#include "game/common/frontend/photo_hide.h"
#include "game/common/frontend/picture_motion.h"
#include "game/common/frontend/scene_frame_internal.h"

namespace openrac::frontend {
namespace {

// Captured and displayed transforms of explicit anchors, indexed by game address.
using EffectParents = std::unordered_map<std::uint32_t, EffectParent>;

// Current and displayed transforms of callback owners with co-located rendered bodies.
using CallbackParents =
    std::unordered_map<std::uint32_t, std::pair<renderer::Mat4, renderer::Mat4>>;

// Collects only physical attachment anchors, excluding generic callback owners.
std::unordered_set<std::uint32_t> effect_attachment_addresses(const Kept& scene) {
    std::unordered_set<std::uint32_t> wanted;

    // Callback ownership does not attach world-space trails or beams.
    for (const auto& quad : scene.effects) {
        // A quad with an anchor names it; 0 means none.
        if (quad.attachment != 0) {
            wanted.insert(quad.attachment);
        }
    }

    // Delayed strips need rebasing even when the display is exactly on a simulation tick.
    for (const auto& strip : scene.strips) {
        // A strip whose last tick had a parent needs that parent's move.
        if (strip.previous_parent != 0) {
            wanted.insert(strip.previous_parent);
        }
    }

    return wanted;
}

// Returns the moves of the `wanted` parents drawn as meshes, blended `alpha` of the way from the
// last tick's matrix to this tick's.
EffectParents drawn_effect_parents(
    const Kept& scene, const std::unordered_set<std::uint32_t>& wanted, float alpha
) {
    EffectParents parents;

    // Only parents retained across adjacent ticks have a usable source transform.
    for (std::size_t n = 0; n < scene.live.size() && n < scene.addresses.size(); ++n) {
        const std::uint32_t address = scene.addresses[n];

        // Only mobys an effect is attached to are wanted.
        if (!wanted.contains(address)) {
            continue;
        }

        const auto previous = scene.prev_matrices.find(address);
        const renderer::Mat4& current = scene.live[n].matrix;

        const renderer::Vec3* pace = moby_pace(scene, address);

        // A parent that was not drawn last tick, or jumped (a reused slot or a teleport), has
        // nothing to blend from.
        if (previous == scene.prev_matrices.end() || !same_moby(previous->second, current, pace)) {
            continue;
        }

        parents.emplace(
            address,
            EffectParent{
                previous->second, current, blend_matrix(previous->second, current, alpha, pace)
            }
        );
    }

    return parents;
}

// Resolves only explicitly attached effects against the same transforms as the visible mobys.
EffectParents effect_parents(const SceneFrame& frame) {
    const Kept& scene = frame.scene;

    // Loading and camera cuts have no adjacent parent snapshot to interpolate.
    if (!scene.has_prev_state) {
        return {};
    }

    const auto wanted = effect_attachment_addresses(scene);

    // Avoid scanning the mobys when the scene has no explicitly attached effects.
    if (wanted.empty()) {
        return {};
    }

    EffectParents parents = drawn_effect_parents(scene, wanted, frame.output.alpha);

    // Callback-only objects still have captured transforms even when no mesh was selected.
    for (const std::uint32_t address : wanted) {
        // A parent found among the drawn mobys is already resolved.
        if (parents.contains(address)) {
            continue;
        }

        // An anchor not drawn as a mesh still has its matrices in the captured moby lists.
        if (const auto parent = captured_effect_parent(
                scene.prev_state.mobys, scene.state.mobys, address, frame.output.alpha
            )) {
            parents.emplace(address, *parent);
        }
    }

    return parents;
}

// Moves delayed, explicitly attached strips to their parents' displayed transforms.
void set_attached_strips(SceneFrame& frame, const EffectParents& parents) {
    const Kept& scene = frame.scene;

    // Most scenes have no attachments; leave their vertex buffer shared with the snapshot.
    if (!std::any_of(scene.strips.begin(), scene.strips.end(), [&](const auto& strip) {
            return parents.contains(strip.previous_parent);
        })) {
        return;
    }

    frame.strip_vertices = scene.strip_vertices;

    // Each captured strip owns a distinct vertex range in the snapshot.
    for (const auto& strip : scene.strips) {
        const auto parent = parents.find(strip.previous_parent);

        // A strip whose parent did not resolve stays where the tick put it.
        if (parent == parents.end()) {
            continue;
        }

        const std::size_t first = strip.first;
        const std::size_t count = strip.count;

        // Malformed packet ranges cannot address the scratch buffer.
        if (first > frame.strip_vertices.size() || count > frame.strip_vertices.size() - first) {
            continue;
        }

        // Each vertex of the strip moves with its parent.
        for (auto& vertex : std::span(frame.strip_vertices).subspan(first, count)) {
            float point[3] = {vertex.x, vertex.y, vertex.z};

            follow_strip_parent(point, parent->second, strip.previous_parent_position_only);
            vertex.x = point[0];
            vertex.y = point[1];
            vertex.z = point[2];
        }
    }

    frame.input.strip_vertices = frame.strip_vertices;
}

// The moves of the mobys that carry their effect quads (EffectQuad::parent), by address: this
// tick's matrix and the one this frame draws the moby with, part way from the last tick's
// (blend_matrix). Only an owner that is not drawn itself but has a drawn moby at its own place,
// its body: level 5's ship, 0x018C7400 in the challenge, whose flame func_L05_004186D8 places by
// its rotation +0xC0 and position +0x10, while its body is drawn as other mobys at its place
// (classes 4305 to 4325). Its quads move as that body does. Others' quads stay where the tick has
// them: a callback's argument is often a moby whose quads are not on it (a Lancer shot's trail
// reaching back along its path, beams to far points), and turning those with the moby tore them
// into stray lines.
CallbackParents owner_moves(const Kept& scene, float alpha) {
    CallbackParents moves;

    // At the tick itself, or with no tick before, every quad is already where it is drawn.
    if (alpha >= 1.0f || !scene.has_prev_state) {
        return moves;
    }

    const std::unordered_set<std::uint32_t> drawn_here(
        scene.addresses.begin(), scene.addresses.end()
    );
    std::unordered_set<std::uint32_t> owners;

    // An owner is a quad's callback moby that is not drawn itself.
    for (const renderer::EffectQuad& q : scene.effects) {
        // A quad whose owner is drawn itself moves with it already, so that owner needs no body.
        if (q.parent != 0 && !drawn_here.contains(q.parent)) {
            owners.insert(q.parent);
        }
    }

    // Each owner looks for its body among the drawn mobys.
    for (const host::LiveMoby& m : scene.state.mobys) {
        // Only owners of a quad are wanted.
        if (!owners.contains(m.address)) {
            continue;
        }

        // The drawn moby at its place this tick, drawn the tick before too.
        for (std::size_t n = 0; n < scene.live.size() && n < scene.addresses.size(); ++n) {
            const renderer::Mat4& now = scene.live[n].matrix;

            const float dx = now[12] - m.matrix[12];
            const float dy = now[13] - m.matrix[13];
            const float dz = now[14] - m.matrix[14];
            const auto last = scene.prev_matrices.find(scene.addresses[n]);

            // A drawn moby within a thousandth of a unit of the owner (squared distance under 1e-6)
            // is its body, if it was drawn last tick.
            if (dx * dx + dy * dy + dz * dz < 1e-6f && last != scene.prev_matrices.end()) {
                moves.emplace(
                    m.address,
                    std::pair{
                        now,
                        blend_matrix(last->second, now, alpha, moby_pace(scene, scene.addresses[n]))
                    }
                );
                break;
            }
        }
    }

    return moves;
}

// Follows a callback's co-located rendered body when no explicit anchor handled the quad.
bool follow_callback_parent(renderer::EffectQuad& quad, const CallbackParents& parents) {
    const auto parent = parents.find(quad.parent);

    // Generic callback arguments can describe world-space effects without a matching body.
    if (parent == parents.end()) {
        return false;
    }

    // Each corner moves as the body moves from this tick to the drawn frame.
    for (auto& corner : quad.corner) {
        follow_moby(parent->second.first, parent->second.second, corner);
    }

    return true;
}

// Interpolates current quads from explicit anchors, callback bodies or matching slot history.
void set_effect_quads(SceneFrame& frame, const EffectParents& attachments) {
    const Kept& scene = frame.scene;
    const float alpha = frame.output.alpha;

    // Current-tick quads already occupy their final positions at the endpoint.
    if (alpha >= 1.0f || scene.effects.empty()) {
        return;
    }

    // Resolved explicit attachments do not need the more restrictive callback-body search.
    const bool callback_owned =
        std::any_of(scene.effects.begin(), scene.effects.end(), [&](const auto& quad) {
            return quad.parent != 0 && !attachments.contains(quad.attachment);
        });
    // Only a callback without an explicit attachment needs a co-located body.
    const auto parents = callback_owned ? owner_moves(scene, alpha) : CallbackParents{};

    // No resolved anchor or retained slot can move these quads.
    if (parents.empty() && attachments.empty() && scene.prev_effect_corners.empty()) {
        return;
    }

    auto& effects = frame.owner.effects;

    effects.clear();
    effects.reserve(scene.effects.size());

    // Copy each quad as it moves so a second pass need not read the whole list again.
    for (std::size_t n = 0; n < scene.effects.size(); ++n) {
        renderer::EffectQuad& quad = effects.emplace_back(scene.effects[n]);

        // Explicit anchors also cover new particles whose slots have no history yet.
        if (quad.attachment != 0) {
            const auto attachment = attachments.find(quad.attachment);

            // An unresolved anchor can still have a callback body or slot.
            if (attachment != attachments.end()) {
                follow_effect_parent(quad, attachment->second);
                continue;
            }
        }

        // Legacy callback effects can follow their separately rendered bodies.
        if (quad.parent != 0 && follow_callback_parent(quad, parents)) {
            continue;
        }

        // Without either parent the quad can still follow its slot from the last tick.
        scene.prev_effect_corners.blend(quad, n, alpha);
    }

    frame.input.effects = effects;
}

// The mobys photo mode leaves out of this frame, with the hero's own drawn ones when he is hidden
// (a game that lists no hero mobys). Empty when nothing is hidden.
HiddenMobys hidden_mobys(const SceneFrame& frame) {
    HiddenMobys hidden;
    const auto& photo = frame.output.camera_debug.photo;
    const Kept& scene = frame.scene;

    // Not in photo mode.
    if (!photo) {
        return hidden;
    }

    hidden.addresses = photo->hidden_mobys;

    // The hero's instances, as hide_hero_instances hides them.
    for (std::size_t n = 0; n < scene.live.size() && n < scene.addresses.size(); ++n) {
        // Only while he is hidden.
        if (photo->hide_hero && scene.live[n].hero) {
            hidden.addresses.push_back(scene.addresses[n]);
        }
    }

    std::sort(hidden.addresses.begin(), hidden.addresses.end());

    // Every moby, and the room each hidden one takes.
    for (const host::LiveMoby& moby : scene.state.mobys) {
        hidden.live.push_back(moby.address);

        // One without a sphere (radius 0) has no room to test.
        if (moby.world_sphere[3] > 0.0f && hidden.has(moby.address)) {
            hidden.spheres.push_back(moby.world_sphere);
        }
    }

    std::sort(hidden.live.begin(), hidden.live.end());

    return hidden;
}

// Leaves out the effects of the mobys photo mode hides, by drawing them at no size.
void hide_photo_effects(SceneFrame& frame) {
    const HiddenMobys hidden = hidden_mobys(frame);

    // Nothing hidden: the lists stay shared with the snapshot.
    if (hidden.addresses.empty()) {
        return;
    }

    auto& quads = frame.owner.effects;

    // Interpolated corners already live in the renderer's scratch space.
    if (frame.input.effects.data() != quads.data()) {
        quads = frame.scene.effects;
    }

    // Each quad of a hidden moby.
    for (renderer::EffectQuad& quad : quads) {
        // Each flake can lie on a different moby.
        if (quad.weather) {
            hide_weather(hidden, quad, frame.output.alpha);
            continue;
        }

        // The others are drawn as they are.
        if (hides_quad(hidden, quad)) {
            collapse_quad(quad);
        }
    }

    frame.input.effects = quads;

    std::vector<renderer::EffectVertex> vertices(
        frame.input.strip_vertices.begin(), frame.input.strip_vertices.end()
    );

    // Each strip of a hidden moby.
    for (const renderer::EffectStrip& strip : frame.input.strips) {
        // A malformed range names no vertices.
        if (strip.first > vertices.size() || strip.count > vertices.size() - strip.first) {
            continue;
        }

        const auto own = std::span(vertices).subspan(strip.first, strip.count);

        // The others are drawn as they are.
        if (hides_strip(hidden, strip, own)) {
            collapse_strip(own);
        }
    }

    frame.strip_vertices = std::move(vertices);
    frame.input.strip_vertices = frame.strip_vertices;
}

// Moves the pictures that are projected on strips, in a frame between two pictures, as move_strips
// does the strips.
void slide_pictures(SceneFrame& frame) {
    const Kept& scene = frame.scene;
    const float alpha = frame.output.alpha;

    // At a picture itself nothing moves, and most games say nothing of the last one.
    if (alpha >= 1.0f || scene.picture_slides.empty()) {
        return;
    }

    // Strips that moved have been copied already.
    if (frame.strip_vertices.empty()) {
        frame.strip_vertices = scene.strip_vertices;
    }

    for (const renderer::PictureSlide& slide : scene.picture_slides) {
        // Hold to the vertices there are, and to a shot that goes on.
        if (slide.first > frame.strip_vertices.size()
            || slide.before.size() > frame.strip_vertices.size() - slide.first
            || !shot_goes_on(scene, slide.view)) {
            continue;
        }

        slide_picture(
            std::span(frame.strip_vertices).subspan(slide.first, slide.before.size()),
            slide.before,
            alpha
        );
    }

    frame.input.strip_vertices = frame.strip_vertices;
}

// Draws the strips, in a frame between two pictures, part way from where the game says their
// vertices were in the last one. A view whose camera cut shows them where they are.
void move_strips(SceneFrame& frame) {
    const Kept& scene = frame.scene;
    const float alpha = frame.output.alpha;

    // At a picture itself nothing moves, and most games say nothing of the last one.
    if (alpha >= 1.0f || scene.strip_previous.empty()
        || scene.strip_previous.size() != scene.strip_vertices.size()) {
        return;
    }

    // Strips that follow a parent have been copied already.
    if (frame.strip_vertices.empty()) {
        frame.strip_vertices = scene.strip_vertices;
    }

    for (const renderer::EffectStrip& strip : scene.strips) {
        // Hold to the vertices there are, and to a shot that goes on.
        if (strip.first > frame.strip_vertices.size()
            || strip.count > frame.strip_vertices.size() - strip.first
            || !shot_goes_on(scene, strip.view)) {
            continue;
        }

        move_vertices(
            std::span(frame.strip_vertices).subspan(strip.first, strip.count),
            std::span(scene.strip_previous).subspan(strip.first, strip.count),
            alpha
        );
    }

    frame.input.strip_vertices = frame.strip_vertices;
}

// Lays the strips that follow a free camera for the one this frame is drawn with.
void set_camera_strips(SceneFrame& frame) {
    const auto strips = frame.input.strips;

    // Only a free camera has any.
    if (!frame.output.freecam || std::ranges::none_of(strips, [](const auto& strip) {
            return strip.follow != nullptr;
        })) {
        return;
    }

    const auto& view = frame.input.camera.view;
    std::vector<renderer::EffectVertex> vertices(
        frame.input.strip_vertices.begin(), frame.input.strip_vertices.end()
    );

    // The view's third row is the camera's back axis (DebugCamera::apply).
    if (lay_camera_strips(
            strips, vertices, frame.input.camera.position, {-view[2], -view[6], -view[10]}
        )) {
        frame.strip_vertices = std::move(vertices);
        frame.input.strip_vertices = frame.strip_vertices;
    }
}

}  // namespace

void set_effects(SceneFrame& frame) {
    frame.input.strip_vertices = frame.scene.strip_vertices;
    frame.input.strips = frame.scene.strips;
    frame.input.effects = frame.scene.effects;
    frame.input.weather_alpha = frame.output.alpha;
    const auto attachments = effect_parents(frame);

    set_attached_strips(frame, attachments);
    move_strips(frame);
    slide_pictures(frame);

    if (frame.output.alpha < 1.0f && !frame.scene.split_motion.points.empty()) {
        if (frame.strip_vertices.empty()) {
            frame.strip_vertices = frame.scene.strip_vertices;
        }
        frame.scene.split_motion.move_strips(frame.strip_vertices, frame.output.alpha);
        frame.input.strip_vertices = frame.strip_vertices;
    }
    set_camera_strips(frame);
    set_effect_quads(frame, attachments);
    hide_photo_effects(frame);
    // A moved strip uses scratch vertices and a split view draws its own subset of the list.
    frame.input.captured_strips = frame.strip_vertices.empty() && !split_screen(frame.scene);
    // OPENRAC_EFFECT_QUADS_OFF: the quads are not in the display list, so the PS2 model check
    // (regress.py oracle) leaves them out of the port's picture too.
    static const bool quads_off = env::flag(env::Var::EffectQuadsOff);

    // The model cannot draw them here, so neither picture has them.
    if (quads_off) {
        frame.input.effects = {};
    }
}

}  // namespace openrac::frontend
