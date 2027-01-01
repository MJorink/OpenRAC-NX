// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What is still heard of a sound that was cut: its next few frames, falling to silence. They are worked
// out at the cut, all at once, from a copy of the voice. So the sound itself is over, or stands still, at
// the very frame the game was told, its bank can go, and its voice can play another.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/dsp/ramp.h"

namespace openrac::taunter {

// Room for the next frames of something that is cut, silent at first.
class NextFrames {
public:
    // Returns the first `frames` of them, kPauseFade at most.
    [[nodiscard]] std::span<float> first(std::int32_t frames) noexcept {
        return std::span(m_frames).first(static_cast<std::size_t>(frames) * 2);
    }

private:
    std::array<float, static_cast<std::size_t>(kPauseFade) * 2> m_frames{};  // Interleaved stereo.
};

// The frames to come, interleaved stereo, of everything that was cut on one bus. A value type; the mixer
// thread's.
class TailBuffer {
public:
    // Adds `frames`, kPauseFade at most, in a straight line down to silence.
    void add(std::span<const float> frames) noexcept {
        const std::size_t count = frames.size() / 2;
        const float step = 1.0f / static_cast<float>(count);

        // The first is as loud as the sound was.
        for (std::size_t n = 0; n < count; ++n) {
            const float level = 1.0f - static_cast<float>(n) * step;

            m_frames[n * 2] += frames[n * 2] * level;
            m_frames[n * 2 + 1] += frames[n * 2 + 1] * level;
        }

        m_left = std::max(m_left, count);
    }

    // Adds the next frames to `out`, and lets them go. Only while it is not empty().
    void take(std::span<float> out) noexcept {
        const std::size_t count = std::min(m_left, out.size() / 2) * 2;

        // Sample by sample.
        for (std::size_t n = 0; n < count; ++n) {
            out[n] += m_frames[n];
        }

        // What is left moves to the front, silence behind it.
        std::shift_left(m_frames.begin(), m_frames.end(), static_cast<std::ptrdiff_t>(count));
        std::fill_n(m_frames.end() - static_cast<std::ptrdiff_t>(count), count, 0.0f);
        m_left -= count / 2;
    }

    // Returns whether nothing is to come.
    [[nodiscard]] bool empty() const noexcept { return m_left == 0; }

private:
    std::array<float, static_cast<std::size_t>(kPauseFade) * 2> m_frames{};  // From now on.
    std::size_t m_left = 0;  // How many of them there are.
};

}  // namespace openrac::taunter
