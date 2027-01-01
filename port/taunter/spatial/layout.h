// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the mix is made for, and the feeds a sound with a place is shared out among on the way there.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/api/types.h"
#include "taunter/dsp/ramp.h"
#include "taunter/mix/bus.h"

namespace openrac::taunter {

// The samples of a frame are front left and right; of the surround layouts then centre, the low frequencies'
// (always silent), back left and right (5.1's are at the sides), then side left and right.

// The most samples a frame has, and the most feeds a layout.
constexpr std::size_t kMostChannels = 8;
constexpr std::size_t kMostFeeds = 18;
// The first two feeds of each layout are the left and the right side as they are, for what has no place. In
// headphones the others are the directions of the head's filters.
constexpr std::size_t kFrontFeeds = 2;

// Returns how many samples a frame of `layout` has.
constexpr std::size_t channels_of(Layout layout) noexcept {
    // The surround ones alone have more than two.
    if (layout == Layout::Surround71) {
        return 8;
    }

    return layout == Layout::Surround51 ? 6 : 2;
}

// Returns how many feeds `layout` has: its loudspeakers, or its directions too.
constexpr std::size_t feeds_of(Layout layout) noexcept {
    return layout == Layout::Headphones ? kMostFeeds : channels_of(layout);
}

// A few frames of each feed, mono. A value type; the mixer thread's.
class Feeds {
public:
    // The most frames: of one mix, or of what is left of a sound that was cut.
    static constexpr std::size_t kRoom =
        std::max(kMostFrames, static_cast<std::size_t>(kPauseFade));

    // Makes all of them silent for the next `frames` frames, kRoom at most.
    void clear(std::size_t frames) noexcept {
        m_frames = frames;
        m_used = {};
    }

    // Returns the frames of feed `feed` to add to, and counts it as used.
    [[nodiscard]] std::span<float> use(std::size_t feed) noexcept {
        // The silence is written only when something is to be added to it.
        if (!m_used[feed]) {
            std::ranges::fill(frames(feed), 0.0f);
            m_used[feed] = true;
        }

        return frames(feed);
    }

    // Returns its frames, which say nothing unless it is used().
    [[nodiscard]] std::span<float> frames(std::size_t feed) noexcept {
        return std::span(m_samples[feed]).first(m_frames);
    }

    // Returns whether anything was put on it since it was cleared.
    [[nodiscard]] bool used(std::size_t feed) const noexcept { return m_used[feed]; }

    // Returns how many frames there are.
    [[nodiscard]] std::size_t size() const noexcept { return m_frames; }

private:
    std::array<std::array<float, kRoom>, kMostFeeds> m_samples{};  // By feed.
    std::array<bool, kMostFeeds> m_used{};                         // By feed.
    std::size_t m_frames = 0;                                      // How many are in use.
};

}  // namespace openrac::taunter
