// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Captured scenery transforms, lighting and persistent visibility, independent of rendering.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "game/common/draw_distance_list.h"
#include "game/common/profile.h"
#include "polaris/features/scene/level_renderer.h"

namespace openrac::frontend {

// Owned scenery records and their resolved draw-distance caps.
struct CapturedScenery {
    scene::GameScenery scenery;  // Immutable after capture.
    std::uint32_t tie_cap = 0;   // World units; zero when unavailable.
    float shrub_cap = 0.0f;      // World units; zero when unavailable.
};

// The ties that keep the game's own draw distance at every scale: those whose class is listed.
struct GameDistanceTies {
    std::span<const int> classes;                    // Each tie's class, in the records' order.
    const host::DrawDistanceList* listed = nullptr;  // The listed classes; null for none.
};

// Where a game keeps two of the words the capture reads, from the word that points at the ties'
// records.
struct SceneryLayout {
    std::uint32_t tie_cap_after = 0x48;   // the ties' cap (GameProfile::tie_cap_after_records)
    std::uint32_t terrain_before = 0x44;  // the terrain (GameProfile::terrain_before_tie_records)
    // The table of the ties' classes (GameProfile::tie_class_table); 0: neither the ties'
    // occlusion words nor their near faces are read.
    std::uint32_t tie_classes = 0;
    // The caller's profile decodes any colours in the tie records during capture.
    const host::GameProfile* profile = nullptr;
};

// Reads records on the capture thread; `words` names matrix and record-pointer globals from
// the game profile, `counts` is how many ties and shrubs the game holds, and
// `scale` is zero for unlimited.
// `words_level`: the level whose program the words are named in (GameProfile::
// scenery_matrices_level), -1 the executable's; `game_distance`: the ties `scale` does not reach.
CapturedScenery capture_scenery(
    std::span<const std::uint8_t> ram,
    const std::array<std::uint32_t, 4>& words,
    const host::GameState& state,
    float scale,
    const std::array<std::size_t, 2>& counts,
    int words_level = -1,
    const SceneryLayout& layout = {},
    const GameDistanceTies& game_distance = {}
);

// Puts layer `k` (0 the ties, 1 the shrubs) of `scenery`, captured in the game's records' order,
// in the order of the `loaded` instances of an edited list, each at its number in `records`. One
// without a record (-1) is as loaded: neither moved, hidden, lit nor swayed by the game.
void order_as_loaded(
    scene::GameScenery& scenery,
    std::size_t k,
    std::span<const int> records,
    std::span<const scene::Instance> loaded
);

// Shows again the ties and shrubs of `hidden` in `scenery`, captured in the game's records' order.
void show_hidden(scene::GameScenery& scenery, const host::HiddenScenery& hidden);

// Marks as far each captured terrain fragment in one of `boxes` of `level` while the camera at
// `eye` (world units) is beyond that box's reach, at every draw distance.
void hide_near_terrain(
    scene::GameScenery& scenery,
    std::span<const host::NearTerrain> boxes,
    int level,
    const std::array<float, 3>& eye
);

}  // namespace openrac::frontend
