// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The end of the mix, after the engine: the player's volume, the two limiters, one for what is heard, with the
// voice chat, and one for the dump file, without, and the tap for the echo.

#pragma once

#include <cstddef>
#include <span>

#include "taunter/api/echo_tap.h"
#include "taunter/api/engine.h"
#include "taunter/dsp/ramp.h"
#include "taunter/mix/limiter.h"

namespace openrac::taunter {

// The last steps. The rendering thread's alone: nothing here locks, waits, allocates or frees.
class Master {
public:
    // One whose limiters look `ahead` frames ahead.
    explicit Master(std::size_t ahead = kLookAhead) : m_heard(ahead), m_dumped(ahead) {}

    // Turns `mix`, `channels` samples a frame, down to `volume`, 0 to 1. A new one takes a few milliseconds, as muting
    // does.
    void turn_down(std::span<float> mix, float volume, std::size_t channels = 2) noexcept;

    // Does all of it to `mix`, what `engine` rendered last: the volume, and its voice chat. `recorded`, stereo
    // or empty, gets what a recording may have: everything but the chat, through a limiter that knows nothing of it.
    // What is for other loudspeakers is then in its two sides, 3 dB down.
    void finish(
        Engine& engine,
        std::span<float> mix,
        float volume,
        std::span<float> recorded,
        Layout layout = Layout::Stereo
    ) noexcept;

    // Returns the tap of what finish() makes.
    [[nodiscard]] EchoTap& echo() noexcept { return m_echo; }

    // Returns the limiter of what is heard, and that of the dump file: a voice that turns the one down
    // leaves no trace in the other.
    [[nodiscard]] Limiter& heard() noexcept { return m_heard; }

    [[nodiscard]] Limiter& dumped() noexcept { return m_dumped; }

private:
    Ramp m_volume;     // turn_down()'s.
    Limiter m_heard;   // For the device.
    Limiter m_dumped;  // For the file.
    EchoTap m_echo;    // echo()'s.
};

}  // namespace openrac::taunter
