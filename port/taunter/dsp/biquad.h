// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A filter of the second order for the two sides of a sound: what is below, or above, a tone goes through, and the
// rest falls by 12 dB an octave (a Butterworth filter by the bilinear transform, as in every textbook).

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>

namespace openrac::taunter {

// What a filter lets through.
enum class Pass : std::uint8_t {
    Low,
    High
};

// The filter. A value type; the mixer thread's.
class Biquad {
public:
    // Makes the one for `pass` whose edge is at `hertz`, for the output's 48 kHz.
    Biquad(Pass pass, float hertz) noexcept {
        const float turn = 2.0f * std::numbers::pi_v<float> * hertz / 48'000.0f;
        const float cosine = std::cos(turn);
        const float width = std::sin(turn) / std::numbers::sqrt2_v<float>;
        const float all = 1.0f + width;
        const float edge = pass == Pass::Low ? 1.0f - cosine : 1.0f + cosine;

        m_ends = edge / 2.0f / all;
        m_middle = (pass == Pass::Low ? edge : -edge) / all;
        m_last = -2.0f * cosine / all;
        m_before = (1.0f - width) / all;
    }

    // Changes the next frames, interleaved stereo.
    void run(std::span<float> frames) noexcept {
        for (std::size_t n = 0; n + 1 < frames.size(); n += 2) {
            frames[n] = step(m_sides[0], frames[n]);
            frames[n + 1] = step(m_sides[1], frames[n + 1]);
        }
    }

    // Forgets what it heard.
    void clear() noexcept { m_sides = {}; }

private:
    // Returns what comes of `x`, after what `side` remembers.
    float step(std::array<float, 2>& side, float x) const noexcept {
        const float y = m_ends * x + side[0];

        side[0] = m_middle * x - m_last * y + side[1];
        side[1] = m_ends * x - m_before * y;

        return y;
    }

    float m_ends = 0.0f;    // The weight of this frame and of the one before the last.
    float m_middle = 0.0f;  // Of the last frame.
    float m_last = 0.0f;    // Of what came of that,
    float m_before = 0.0f;  // and of what came before.
    std::array<std::array<float, 2>, 2> m_sides{};  // What the left and the right side remember.
};

}  // namespace openrac::taunter
