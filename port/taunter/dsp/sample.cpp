// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Puts the frames at the ends of a sample (sample.h).

#include "taunter/dsp/sample.h"

#include <algorithm>

namespace openrac::taunter {

Sample::Sample(std::span<const std::int16_t> frames, int channels)
    : m_size(frames.size() / static_cast<std::size_t>(channels)),
      m_channels(channels) {
    const auto width = static_cast<std::size_t>(channels);

    // Silence at either end.
    m_frames.assign((kFramesBefore + m_size + kFramesAfter) * width, 0);
    std::copy_n(
        frames.begin(),
        m_size * width,
        m_frames.begin() + static_cast<std::ptrdiff_t>(kFramesBefore * width)
    );
}

Sample::Sample(std::span<const std::int16_t> frames, int channels, std::size_t loop_start)
    : Sample(frames, channels) {
    // Nothing to go back to.
    if (m_size == 0) {
        return;
    }

    m_looped = true;
    m_loop_start = std::min(loop_start, m_size - 1);
    const auto width = static_cast<std::size_t>(channels);
    const std::size_t end = (kFramesBefore + m_size) * width;

    // What comes after the end is the loop, again and again where it is shorter than the filter: each
    // sample is the one a loop's length before.
    for (std::size_t n = 0; n < kFramesAfter * width; ++n) {
        m_frames[end + n] = m_frames[end + n - (m_size - m_loop_start) * width];
    }
}

}  // namespace openrac::taunter
