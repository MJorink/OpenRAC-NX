// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where the game's sounds are and what the world around them is like, told to the sound engine as far as it
// wants to know: for its layouts with places, and for the effects that are on (taunter/api/effects.h).

#pragma once

#include <array>
#include <cstdint>

namespace openrac::program {

// Tells it, once a tick. With OPENRAC_SOUND_LOG the log has each sound's place once.
void place_sounds();

// Notes that something blew up at `position`, three floats in the world, `size` big, 1 being an ordinary blast.
void sound_blast(const float* position, float size);

// Returns how much of the voice of the player numbered `player`, who is at `position`, stands behind walls, 0 to 1;
// 0 while no effect asks for it.
float voice_walls(std::uint32_t player, const float* position);

// The mods' sounds that are somewhere (openrac_api.sound_play_at): a voice, as those of openrac_sound_mod_play().
struct ModPlace {
    std::array<float, 3> position{};  // Where, in the world.
    float near = 0.0f;                // Up to here it is as loud as it is,
    float far = 1.0f;  // and from here on not heard, falling with the square of what is left.
};

// Plays loaded sound `sound` from `place`, at `volume` and `pitch`, 1 being its own. Returns its voice, or 0. It is
// kept where it is for the camera from tick to tick; with two on the screen it is as far as from the nearer one.
std::uint32_t mod_sound_play_at(
    int sound, const ModPlace& place, float volume, float pitch, bool loop
);
// Has the voice be at `position` from now on. Returns 1, or 0 when it is over or was not played from anywhere.
int mod_sound_move(std::uint32_t voice, const float* position);
// Has it have so much, 0 to 1, of the effect `effect` (OPENRAC_SOUND_EFFECT_*). Returns 1, or 0 when it is over or
// the engine has no such effect.
int mod_sound_effect(std::uint32_t voice, int effect, float amount);
// Changes its volume and pitch, as openrac_sound_mod_set() does for every voice.
int mod_sound_set(std::uint32_t voice, float volume, float pitch);

}  // namespace openrac::program
