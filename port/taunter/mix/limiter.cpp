// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The limiter (limiter.h).

#include "taunter/mix/limiter.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openrac::taunter {
namespace {

// The output's rate.
constexpr float kRate = 48'000.0f;
// Below this gain a frame counts as turned down.
constexpr float kNoted = 0.99f;
// Above this one it is all the way back, by 0.004 dB: near 1 a float's steps are too coarse to go on.
constexpr float kWhole = 0.9995f;

}  // namespace

// Worked out here and not at the first frame: a static value's first use takes a lock.
Limiter::Limiter(std::size_t ahead)
    : m_ahead(std::min(ahead, kLookAhead)),
      m_recover(1.0f - std::exp(-1.0f / (kReleaseSeconds * kRate))),
      m_sum(static_cast<double>(m_ahead)),
      m_whole(m_ahead) {
    m_gains.fill(1.0f);
}

void Limiter::process(std::span<float> frames, std::size_t channels) noexcept {
    // Frame by frame.
    for (std::size_t n = 0; n + channels <= frames.size(); n += channels) {
        const std::span<float> frame = frames.subspan(n, channels);
        float peak = 0.0f;

        for (const float sample : frame) {
            peak = std::max(peak, std::abs(sample));
        }

        const float gain = next_gain(peak);

        // For the log.
        if (gain < kNoted) {
            ++m_taken.limited;
            m_taken.lowest = std::min(m_taken.lowest, gain);
        }

        const std::size_t in = m_frame % kPlaces * kMostSides;
        const std::size_t out = (m_frame - m_ahead) % kPlaces * kMostSides;

        for (std::size_t c = 0; c < channels; ++c) {
            m_inside[in + c] = frame[c];
            frame[c] = std::clamp(m_inside[out + c] * gain, -1.0f, 1.0f);
        }

        ++m_frame;
    }
}

float Limiter::next_gain(float peak) noexcept {
    // Back towards 1, unless a frame inside would pass the ceiling so.
    m_gain += (1.0f - m_gain) * m_recover;

    if (m_ahead == 0) {
        if (peak * m_gain > kCeiling) {
            m_gain = kCeiling / peak;
        }

        return m_gain;
    }

    m_gain = std::min(m_gain, lowest(peak > kCeiling ? kCeiling / peak : 1.0f));

    // All the way back.
    if (m_gain > kWhole) {
        m_gain = 1.0f;
    }

    // The mean of the last ones is what a frame gets as it comes out. From the moment a peak went in none
    // of them was higher than it needs, and before that the mean went down there in a line.
    float& last = m_gains[(m_frame - m_ahead) % kPlaces];

    m_sum += static_cast<double>(m_gain) - static_cast<double>(last);
    m_gains[m_frame % kPlaces] = m_gain;
    m_whole = m_gain == 1.0f ? std::min(m_whole + 1, m_ahead) : 0;

    // Nothing to do for a while: the sum's last bits are put right.
    if (m_whole == m_ahead) {
        m_sum = static_cast<double>(m_ahead);
        return 1.0f;
    }

    return static_cast<float>(m_sum / static_cast<double>(m_ahead));
}

float Limiter::lowest(float needed) noexcept {
    // The one that came out with the last frame.
    if (m_first != m_last && m_low[m_first % kPlaces].first + m_ahead < m_frame) {
        ++m_first;
    }

    // Those that need no less than the new one count no more: it stays longer.
    while (m_first != m_last && m_low[(m_last - 1) % kPlaces].second >= needed) {
        --m_last;
    }

    m_low[m_last % kPlaces] = {m_frame, needed};
    ++m_last;

    return m_low[m_first % kPlaces].second;
}

Limiter::Taken Limiter::take() noexcept {
    return std::exchange(m_taken, {});
}

void to_int16(std::span<const float> in, std::span<std::int16_t> out) noexcept {
    const std::size_t count = std::min(in.size(), out.size());

    for (std::size_t n = 0; n < count; ++n) {
        const float sample = std::round(in[n] * 32'767.0f);

        out[n] = static_cast<std::int16_t>(std::clamp(sample, -32'768.0f, 32'767.0f));
    }
}

}  // namespace openrac::taunter
