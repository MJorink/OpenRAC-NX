// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A sound with a place among the loudspeakers: how loud it is on each, and how it gets from one place to the
// next without a step.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/api/voice_source.h"
#include "taunter/dsp/ramp.h"
#include "taunter/spatial/layout.h"

namespace openrac::taunter {

// How a sound is shared out.
struct Pan {
    std::array<float, kMostFeeds> gain{};  // By feed.
    float dull = 0.0f;  // 0 in front, to 1 behind, where its highs are cut softly.
};

// Returns how much of a voice is left at `distance`, in the game's units: all of it up to 8, then less, and never
// under a sixth, so that nobody is silenced by it.
float distance_gain(float distance) noexcept;

// How loud a sound with a place is, all its feeds together as powers, against one without: the voice chat's in stereo,
// where a voice straight ahead has half its level on both sides.
constexpr float kPlacedPower = 0.5f;

// Returns how `place` is shared out in `layout`, its distance included. In stereo by its angle, the law of the voice
// chat since it exists; among more loudspeakers, and in headphones among the directions of the filters, between the
// two next to it, the same power everywhere.
Pan pan(Layout layout, const SoundSpot& place) noexcept;
// The same as if it were right here: for a sound whose volume the game has worked out by its distance.
Pan pan_here(Layout layout, const Direction& direction) noexcept;

// A sound on its way through the panner. A value type; the mixer thread's.
class PlacedSound {
public:
    // Begins at `pan`, as a sound that was not there before.
    void begin(const Pan& pan) noexcept;
    // Goes to `pan` over the next `frames` frames.
    void go_to(const Pan& pan, std::int32_t frames) noexcept;
    // Adds the next frames, `mono`, to `feeds`, which has as many. Changes `mono`.
    void add_to(std::span<float> mono, Feeds& feeds) noexcept;

private:
    std::array<Ramp, kMostFeeds> m_gains;  // By feed.
    Ramp m_dull{0.0f};                     // Pan::dull.
    float m_low = 0.0f;                    // The soft cut's last frame.
};

}  // namespace openrac::taunter
