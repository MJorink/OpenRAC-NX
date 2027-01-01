// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where the game's sounds are. Each game keeps a table of the sounds it plays, a slot each, with the sound
// library's handle and the place in the world, by which it works out their volume and pan. Its profile says
// where that table is (profile.h, SoundSlots); this reads it.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "game/common/profile.h"

namespace openrac::host {

// A sound of the table.
struct HeardSound {
    std::uint32_t handle = 0;          // The sound library's.
    renderer::Vec3 position{};         // In the world, in game units.
    std::array<float, 3> direction{};  // From the camera to it: to the right, up and to the front.
    bool through_walls =
        false;  // The game lets it through walls, or has it as loud from everywhere.
};

// Reads the sounds that play and have a place from `slots` in the game's main memory `ram`, as the camera of `state`
// hears them, into `sounds`, which it empties first. A slot the game plays from the middle is left out, and so is
// one without a handle, or with a place that is none.
void read_heard_sounds(
    std::span<const std::uint8_t> ram,
    const SoundSlots& slots,
    const GameState& state,
    std::vector<HeardSound>& sounds
);

// Finds the sound number `number` of its bank that the game asks the library to start now, in the first slot that is
// not among `taken`, and adds that slot to them. Returns it, without a handle yet; nothing when there is none, or when
// it has no place.
[[nodiscard]] std::optional<HeardSound> find_starting_sound(
    std::span<const std::uint8_t> ram,
    const SoundSlots& slots,
    const GameState& state,
    std::int32_t number,
    std::vector<std::uint32_t>& taken
);

}  // namespace openrac::host
