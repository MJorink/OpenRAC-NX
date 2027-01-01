// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Noise as the console's sound processor makes it (documented: psx-spx, "SPU Noise Generator"):
// sixteen bits that move up by one at a steady pace, a new one coming in that is made from five of
// them. A tone that plays noise has no sample; how fast the noise changes is its note.

#pragma once

#include <algorithm>
#include <cstdint>

namespace openrac::taunter {

// The notes noise has, 0 to 63.
constexpr std::int32_t kNoiseNotes = 64;

// Returns how many times a frame the noise of `note` changes, 1 at most: four steps to an octave.
constexpr float noise_speed(std::int32_t note) noexcept {
    const std::int32_t held = std::clamp(note, 0, kNoiseNotes - 1);

    return std::min(
        static_cast<float>((4 + (held & 3)) << (held >> 2)) / static_cast<float>(0x20000), 1.0f
    );
}

// The noise. A value type; the mixer thread's.
class Noise {
public:
    // Returns the next frame's sample, -1 to 1, and goes on by `speed` changes.
    float next(float speed) noexcept {
        const float sample = static_cast<float>(static_cast<std::int16_t>(m_bits)) / 32768.0f;

        m_due += speed;

        // One change a frame at most.
        if (m_due >= 1.0f) {
            m_due -= 1.0f;
            const unsigned bit =
                ((m_bits >> 15) ^ (m_bits >> 12) ^ (m_bits >> 11) ^ (m_bits >> 10) ^ 1u) & 1u;

            m_bits = static_cast<std::uint16_t>(m_bits << 1 | bit);
        }

        return sample;
    }

private:
    std::uint16_t m_bits = 1;  // The sample now.
    float m_due = 0.0f;        // How much of the next change has passed.
};

}  // namespace openrac::taunter
