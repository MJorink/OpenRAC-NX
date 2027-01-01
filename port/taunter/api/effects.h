// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The effects a player may turn on, as the rest of the port sees them: their names, their words for the menu and
// what the game has to tell the engine for each. They are the rows of effects/effect_table.cpp; whoever lists
// them, saves them or tells the engine which are on goes by that list, so that a new row is all a new effect takes.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace openrac::taunter {

// Some of the effects: bit n is the table's row n.
using EffectSet = std::uint32_t;

// What the game has to tell the engine for an effect. Bits.
enum EffectNeeds : std::uint8_t {
    kNeedsNothing = 0,
    kNeedsPlaces = 1,  // Where each sound is (SoundPlace).
    kNeedsWalls = 2,   // And how much stands before it (SoundPlace::walls).
    kNeedsBlasts =
        4,  // Which sounds are blasts (SoundPlace::blast), and those near by (SoundWorld::stun).
    kNeedsRoom = 8,    // What the listener is in (SoundWorld::closed and size).
    kNeedsWater = 16,  // Whether that is water (SoundWorld::underwater).
    kNeedsTeam = 32,   // Where team mates are who speak (SoundSpot::radio).
};

// What is known of an effect without making it.
struct EffectInfo {
    std::string_view name{};   // In settings.ini: small letters and _.
    std::string_view label{};  // In the menu.
    std::string_view help{};   // What the menu says about it.
    std::uint8_t needs = 0;    // EffectNeeds.
    // A mod's name for it on a sound of its own (OPENRAC_SOUND_EFFECT_*, 1 and up); 0 for none.
    int mod_number = 0;
    bool on_chat = false;  // It is for the other players' voices too, or for them alone.
    bool affects_fairness =
        true;  // It could give an advantage: in a match it is the same for every player.
    bool on_in_campaign = false;  // On until the player says otherwise.
};

// Returns how many there are.
[[nodiscard]] std::size_t effect_count() noexcept;
// Returns number `effect`, below effect_count().
[[nodiscard]] const EffectInfo& effect_info(std::size_t effect) noexcept;

// Returns those that are on until the player says otherwise.
[[nodiscard]] EffectSet usual_effects() noexcept;
// Returns those that could give an advantage.
[[nodiscard]] EffectSet fair_effects() noexcept;

// Returns the effects `names` has, with a comma between two; a name there is not is left out.
[[nodiscard]] EffectSet effects_named(std::string_view names) noexcept;
// Returns the names of `effects`, as effects_named() reads them.
[[nodiscard]] std::string names_of(EffectSet effects);

}  // namespace openrac::taunter
