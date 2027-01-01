// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Transform anchors for captured effects, including objects drawn entirely by callbacks.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "polaris/core/math.h"

namespace openrac::host {
struct LiveMoby;
}

namespace openrac::renderer {
struct EffectQuad;
}

namespace openrac::frontend {

struct SplitMotion;

// Both source ticks and the displayed transform of an effect's anchor.
struct EffectParent {
    renderer::Mat4 previous;  // Source of the delayed display list's vertices.
    renderer::Mat4 current;   // Source of the directly captured quads.
    renderer::Mat4 drawn;     // Transform used to display the anchor this frame.
};

// One tick's corners by motion key or by place. The window thread captures in draw order and
// indexes once before the first frame that needs lookups. The render thread only reads the index.
class QuadHistory {
public:
    // Each entry owns the four homogeneous corners as they were at capture.
    using Corners = std::array<std::array<float, 4>, 4>;
    using Entries = std::vector<std::pair<std::uint64_t, Corners>>;

    // Drops the last capture but keeps its storage for another tick.
    void clear();

    // Records shaped places and drops unstable motion ids from slices of one picture in draw order.
    void capture_places(std::span<renderer::EffectQuad> quads);

    // Keeps named corners from the preceding picture, excluding camera cuts when `views` is given.
    void capture_corners(std::span<const renderer::EffectQuad> quads, const SplitMotion* views);

    // Builds the lookup table on first use, after capture and before handing off the scene.
    void index();

    // Matches the indexed corners to this picture once, after indexing both sets of places.
    // The window thread finishes this before handing the picture to the renderer.
    void match(
        std::span<const renderer::EffectQuad> quads,
        const QuadHistory& last_places,
        const QuadHistory& places
    );

    // Drops the matches when photo mode moves the captured quads.
    void forget_matches() { m_matches.clear(); }

    // Blends the quad at draw position `draw` from its match, if any, on the render thread.
    void blend(renderer::EffectQuad& quad, std::size_t draw, float alpha) const;

    // Returns whether the tick supplied any corners.
    [[nodiscard]] bool empty() const { return m_entries.empty(); }

    // Returns the last entry for `key` in draw order or end() when absent.
    [[nodiscard]] Entries::const_iterator find(std::uint64_t key) const;

    // Returns the sentinel for a missing key.
    [[nodiscard]] Entries::const_iterator end() const { return m_entries.end(); }

    // Returns whether the indexed tick has an entry for `key`.
    [[nodiscard]] bool contains(std::uint64_t key) const { return find(key) != end(); }

    // Returns the place hash, reusing the one at `draw` when its corners still match.
    [[nodiscard]] std::uint64_t place(std::size_t draw, const Corners& corners) const;

private:
    // Returns the slot for `key` or the first free slot in a nonempty table.
    [[nodiscard]] std::size_t slot(std::uint64_t key) const;

    Entries m_entries;                 // Zero keys await a place hash until the first lookup.
    std::vector<std::size_t> m_slots;  // Entry indices plus one, with zero for an unused slot.
    // For shaped places, the entry plus one per draw, or zero for a draw without a place.
    std::vector<std::size_t> m_place_by_draw;
    // For motion keys, the original draw of each entry, including gaps from camera cuts.
    std::vector<std::size_t> m_corner_draws;
    // Previous entry plus one per current draw, or zero to keep the current corners.
    std::vector<std::size_t> m_matches;
};

// Resolves `address` across captured ticks without requiring a visible mesh. Missing, reused or
// discontinuous anchors return no transform; `alpha` is the displayed fraction between ticks.
[[nodiscard]] std::optional<EffectParent> captured_effect_parent(
    std::span<const host::LiveMoby> previous,
    std::span<const host::LiveMoby> current,
    std::uint32_t address,
    float alpha
);

// Moves a current-tick quad to its displayed anchor. Rigid sprites and quads that ask for it
// (EffectQuad::attachment_position_only) follow position alone, preserving their world offset and
// shape even when the anchor turns; other quads follow its axes.
void follow_effect_parent(renderer::EffectQuad& quad, const EffectParent& parent);

// Moves a vertex of a strip laid out at the anchor's previous tick to its displayed anchor: with
// `position_only`, by the anchor's move alone (its world offset kept, as for what is drawn on the
// hero, whose axes turn while his shield and his weapon's beams do not), else through its axes.
void follow_strip_parent(float point[3], const EffectParent& parent, bool position_only);

// Checks the same step, spread and shared corners as blend_effect_quad for a shaped world quad.
[[nodiscard]] bool moves_weather_quad(
    const float (&current)[4][4], const QuadHistory::Corners& previous
);

// Blends retained world-space quad history, preserving rigid sprites' current shape.
// Displacements of four world units or more are treated as reused slots and left unchanged, and so
// is a shaped quad whose last corners do not move with its centre (another quad's corners).
void blend_effect_quad(
    renderer::EffectQuad& quad, const std::array<std::array<float, 4>, 4>& previous, float alpha
);

// Returns a key for where an effect quad lies, from the bits of its four corners.
[[nodiscard]] std::uint64_t quad_place(const float (&corner)[4][4]);
// Returns the same key for corners retained from the last picture.
[[nodiscard]] std::uint64_t quad_place(const std::array<std::array<float, 4>, 4>& corner);

// Checks whether shaped `quad` must stay at its captured place. The two `draws` hint where the
// previous and current corners were captured. It lies where a quad of the last tick lay, or
// `previous` is still a quad of this tick (`places`). A callback numbers its quads in draw order,
// so when the game skips one, the next quad takes its id and names a quad that did not move.
[[nodiscard]] bool keeps_place(
    const renderer::EffectQuad& quad,
    const std::array<std::array<float, 4>, 4>& previous,
    const QuadHistory& last_places,
    const QuadHistory& places,
    std::pair<std::size_t, std::size_t> draws = {}
);

}  // namespace openrac::frontend
