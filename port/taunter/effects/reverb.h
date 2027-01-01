// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The reverb of the game's bank sounds: the console's own network (reverb_network.h), at the depth the game asks for.
//
// A Reverb is one libsd type, with every line it needs. The game thread makes it and lends it to
// the mixer (control/lent_objects.h); another type is another Reverb.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/control/lent_objects.h"
#include "taunter/effects/reverb_network.h"

namespace openrac::taunter {

// One reverb. Made on the game thread; the mixer thread's from then on, and nothing it does there
// locks, waits, allocates, frees or throws.
class Reverb final : public LentObject {
public:
    // Makes the reverb of libsd's `type`, 0 to 9, with its lines silent and its depth at 0.
    // `delay`, 0 to 127, is the length of the echo and delay types' lines. Returns null for a type
    // that has none: 0, which is off, or one there is not.
    static std::unique_ptr<Reverb> make(std::int32_t type, std::int32_t delay);

    // As make(), for a type that has one.
    Reverb(std::int32_t type, std::int32_t delay);

    // Returns whether another `delay` makes another Reverb of `type`: only the echo and delay types
    // look at it.
    static bool has_delay(std::int32_t type) noexcept;

    // Sets the depth, held to 0 to 0x7FFF, at once, and ends a glide. `feedback`, 0 to 127, is the
    // echo and the delay type's alone.
    void set(std::int32_t depth, std::int32_t feedback) noexcept;
    // Moves the depth to `depth` in a straight line over `delta` of the library's ticks of 200
    // frames (the unit is inferred).
    void glide(std::int32_t depth, std::int32_t delta) noexcept;

    // Runs what is sent to it, interleaved stereo, and adds what comes of it to `out`, which is as
    // long. An empty `send` is silence: the tail goes on.
    void add_to(std::span<const float> send, std::span<float> out) noexcept;

private:
    // Goes on by a frame of the glide.
    void move_depth() noexcept;

    std::int32_t m_type;          // libsd's.
    ReverbNetwork m_network;      // The console's.
    float m_depth = 0.0f;         // The depth now, 0 to 0x7FFF.
    float m_target = 0.0f;        // Where a glide ends.
    float m_step = 0.0f;          // Its change a frame.
    std::uint32_t m_gliding = 0;  // The frames it has left.
};

}  // namespace openrac::taunter
