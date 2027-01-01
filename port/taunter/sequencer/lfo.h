// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The slow waves of a sound's script: each moves the sound's volume, pan or pitch up and down. The
// numbers are the library's (OpenGOAL's 989snd names them): a cycle has 2,048 steps, and a wave goes
// from -0x7FFF to 0x7FFF.

#pragma once

#include <cstdint>
#include <optional>

#include "taunter/formats/sound_bank.h"
#include "taunter/sequencer/random.h"

namespace openrac::taunter {

// What a wave moves. The numbers are the library's; any other moves nothing.
enum class LfoTarget : std::uint8_t {
    None = 0,       // Nothing: the wave is off.
    Volume = 1,     // Down from the sound's volume.
    Pan = 2,        // To both sides of it.
    PitchMod = 3,   // The note, up and down.
    PitchBend = 4,  // The bend, up and down.
};

// The shape of a wave. The numbers are the library's; any other is a flat line at 0.
enum class LfoShape : std::uint8_t {
    Sine = 1,
    Square = 2,
    Triangle = 3,
    Saw = 4,
    Random = 5,  // A new value for each half of a cycle.
};

// One wave, running. A value type; the mixer thread's.
class Lfo {
public:
    // A wave that is off.
    Lfo() = default;
    // The wave of an LFO grain's `settings` in a sound of volume `own_volume`, 0 to 127. A random
    // start, and the random shape's first value, are drawn from `random`.
    Lfo(const assets::LfoSettings& settings, std::int32_t own_volume, Random& random) noexcept;

    // Moves on one script tick; the wave moves every other one. Returns what to add to its target
    // when it moved, else nothing. The random shape draws from `random`.
    std::optional<std::int32_t> tick(Random& random) noexcept;

    // Returns what it moves.
    [[nodiscard]] LfoTarget target() const noexcept { return m_target; }

private:
    // Returns the wave at `step` of the cycle.
    std::int32_t wave(std::int32_t step, Random& random) noexcept;

    LfoTarget m_target = LfoTarget::None;  // What it moves.
    LfoShape m_shape = LfoShape::Sine;     // Its shape.
    bool m_inverted = false;               // True when it is upside down.
    std::int32_t m_range = 0;              // How far it moves the target, in the target's unit.
    std::int32_t m_square_end = 0;         // The step at which a square wave falls.
    std::uint32_t m_speed = 0;             // The steps a tick, in 1/65,536.
    std::int32_t m_step = 0;               // Where it is in its cycle, in the same unit.
    std::uint32_t m_ticks = 0;             // The script ticks so far.
    std::int32_t m_value = 0;              // The random shape's value now.
    bool m_first_half = true;              // The half of the cycle that value was drawn for.
};

}  // namespace openrac::taunter
