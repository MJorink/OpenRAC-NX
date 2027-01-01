// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The sound library's arithmetic of volumes and pans, to the last bit: it works in whole numbers and
// cuts off what is left over, so the order of the steps counts. It follows OpenGOAL's 989snd
// (game/sound/989snd, ISC License, Copyright (c) 2020-2026 OpenGOAL Team).

#pragma once

#include <array>
#include <cstdint>

namespace openrac::taunter {

// Full volume, of a sound and of a group.
constexpr std::int32_t kFullVolume = 0x400;
// The library's words in place of a volume or a pan: keep it, or go back to the sound's own.
constexpr std::int32_t kKeepVolume = 0x7FFF'FFFF;
constexpr std::int32_t kOwnPan = -1;
constexpr std::int32_t kKeepPan = -2;

// Returns `pan` in degrees as the same direction from 0 to 359.
int wrap_degrees(int pan) noexcept;

// How loud something is, 0 to 127, and where, in degrees.
struct Place {
    int volume = 0;  // 0 to 127.
    int pan = 0;     // Any number of degrees.
};

// Returns the left and right volume, 0 to 0x7FFE, of `tone` in a sound at `sound`: the volumes multiplied, the pans
// added, on a curve. gains_of() squares both sides. With `squares_pan` the curve is one of constant power before that, as
// in the first version of the library, which leaves half the power in the middle. Else it is one of constant power
// after it, as in the later ones, which square the volumes alone: 3.01 dB more in the middle and the same at a side.
std::array<std::int16_t, 2> sides_of(
    const Place& sound, const Place& tone, bool squares_pan = true
) noexcept;

// Returns the same in mono, where no pan counts: each side has all of the volume.
std::array<std::int16_t, 2> both_sides_of(int sound_volume, int tone_volume) noexcept;

// Returns a tone's `pan`, 0 to 359, in a sound the game asks for at `volume`, for sounds with the
// flag for it: all of it from 854 on, none from 170 down, and in a line between. So a sound close
// by is wide and one far off is a point.
int narrowed(int pan, std::int32_t volume) noexcept;

// Returns the gains, 0 to 1, of `sides` in a group at the master volume `group`: the library squares
// the product, so half the volume is a quarter of the gain.
std::array<float, 2> gains_of(
    const std::array<std::int16_t, 2>& sides, std::int32_t group
) noexcept;

// The third library rounds after each multiplication, before placing the tone on the pan curve. It squares the sound's
// `own` volume and the tone's; with `squares_every` the waves' (`lfo`) and the `asked` one too.
std::array<std::int16_t, 2> separate_sides(
    int asked, int own, int lfo, const Place& tone, bool mono, bool squares_every = false
) noexcept;

// Constant-power pan of one recording.
std::array<float, 2> pan_gains(int pan) noexcept;

}  // namespace openrac::taunter
