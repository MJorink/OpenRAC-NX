// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A sound decoded whole, ready for a voice: 16-bit frames, as its ADPCM or its file gives them, with a
// few more at either end, so that the filter reads past the ends without asking where they are. It is
// made on the thread that loads it, and nothing changes it after.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace openrac::taunter {

// The frames there are before the first and after the last: as many as the widest filter reads backwards
// (resampler.h), and those it reads forwards from a loop's end and as many frames past it.
constexpr std::size_t kFramesBefore = 15;
constexpr std::size_t kFramesAfter = 31;

// One sound in memory. Whoever made it owns it, and keeps it until no voice plays it.
class Sample {
public:
    // Takes `frames`, interleaved in `channels` channels, 1 or 2. One that loops goes back from its end
    // to frame `loop_start`; one past the last counts as the last.
    explicit Sample(std::span<const std::int16_t> frames, int channels = 1);
    Sample(std::span<const std::int16_t> frames, int channels, std::size_t loop_start);

    // Returns how many frames there are, those at the ends not counted.
    [[nodiscard]] std::size_t size() const noexcept { return m_size; }

    // Returns 1 or 2.
    [[nodiscard]] int channels() const noexcept { return m_channels; }

    // Returns whether it plays on from loop_start() at its end.
    [[nodiscard]] bool looped() const noexcept { return m_looped; }

    // Returns the frame a loop goes back to.
    [[nodiscard]] std::size_t loop_start() const noexcept { return m_loop_start; }

    // Returns where frame 0 is. From kFramesBefore frames before it to kFramesAfter past the last there
    // is something to read: silence, or the loop again.
    [[nodiscard]] const std::int16_t* data() const noexcept {
        return m_frames.data() + kFramesBefore * static_cast<std::size_t>(m_channels);
    }

private:
    std::vector<std::int16_t> m_frames;  // The frames, with those at the ends.
    std::size_t m_size = 0;              // The frames without them.
    int m_channels = 1;                  // 1 or 2.
    bool m_looped = false;               // True when it loops.
    std::size_t m_loop_start = 0;        // The frame its loop begins at.
};

}  // namespace openrac::taunter
