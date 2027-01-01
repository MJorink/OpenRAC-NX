// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Where the sounds with a place come together: their feeds, what is left there of those that were cut, and the way
// from there to the loudspeakers or the ears.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/dsp/ramp.h"
#include "taunter/spatial/hrtf.h"
#include "taunter/spatial/layout.h"
#include "taunter/spatial/panner.h"

namespace openrac::taunter {

// The field. The mixer thread's: nothing here locks, waits, allocates or frees. Neither copyable nor movable;
// large, so on the heap.
class Field {
public:
    Field() = default;
    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    // Makes it for `layout`. Returns whether that is another than before: what was in it is gone then, and every
    // sound begins anew.
    bool set_layout(Layout layout) noexcept;

    // Returns the layout.
    [[nodiscard]] Layout layout() const noexcept { return m_layout; }

    // Begins the next `frames` frames, kMostFrames at most, with what is left of cut sounds.
    void begin(std::size_t frames) noexcept;

    // Returns the feeds, to add to.
    [[nodiscard]] Feeds& feeds() noexcept { return m_feeds; }

    // Adds `mono`, the next frames of a sound that is cut, kPauseFade at most, in a line down to silence, from where
    // `sound` is. Changes `mono`.
    void leave(PlacedSound sound, std::span<float> mono) noexcept;

    // Returns whether anything is in it: the feeds, or what the filters remember.
    [[nodiscard]] bool used() const noexcept { return m_used; }

    // Notes that something was added since begin().
    void use() noexcept { m_used = true; }

    // Adds all of it, at `volume` on its way, to the frames `front`, interleaved stereo; and what is for the other
    // loudspeakers to `around`, for each frame a sample for every one of them after the first two.
    void finish(Ramp volume, std::span<float> front, std::span<float> around) noexcept;

private:
    Layout m_layout = Layout::Stereo;  // set_layout()'s.
    Feeds m_feeds;                     // The frames now.
    Feeds m_left;                      // leave()'s.
    std::array<std::array<float, static_cast<std::size_t>(kPauseFade)>, kMostFeeds>
        m_tails{};                  // What is still to come of cut sounds, by feed.
    std::size_t m_tail_frames = 0;  // How many frames of them.
    Hrtf m_hrtf;                    // For headphones.
    std::size_t m_remembers = 0;    // The frames the filters are still heard for.
    bool m_used = false;            // used()'s.
};

}  // namespace openrac::taunter
