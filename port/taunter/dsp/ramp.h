// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A value that goes to another in a straight line instead of jumping there: a jump in loudness is heard
// as a click.

#pragma once

#include <cstdint>

namespace openrac::taunter {

// How many frames a change takes, so that nothing clicks (the plan's chapter 10). START VALUES.
//
// Only the start of a sound is never softened, and a release is what the game's envelope has it be.
constexpr std::int32_t kGainRamp = 64;    // A volume or a pan.
constexpr std::int32_t kStolenFade = 64;  // The rest of a sound whose voice another takes.
constexpr std::int32_t kCutFade = 128;    // The rest of one that is cut: all of them, or a bank's.
// Into a pause, a hold or a gap for want of frames, and the same out of it.
constexpr std::int32_t kPauseFade = 240;
// A reverb that another one takes over from: a quarter of a second. START VALUE.
constexpr std::int32_t kReverbFade = 12'000;

// One value over the output's frames. A value type.
class Ramp {
public:
    // One that stands at `value`.
    constexpr explicit Ramp(float value = 1.0f) noexcept : m_now(value), m_target(value) {}

    // Goes to `value` over `frames` frames from here; at once for 0.
    constexpr void go_to(float value, std::int32_t frames) noexcept {
        m_target = value;
        m_left = value == m_now ? 0 : frames;
        m_step = m_left > 0 ? (value - m_now) / static_cast<float>(m_left) : 0.0f;

        // No way to go.
        if (m_left == 0) {
            m_now = value;
        }
    }

    // Returns the value for the next frame, and goes on by one.
    constexpr float next() noexcept {
        const float value = m_now;

        // The last step lands on the target.
        if (m_left > 0) {
            --m_left;
            m_now = m_left == 0 ? m_target : m_now + m_step;
        }

        return value;
    }

    // Goes on by `frames` frames.
    constexpr void skip(std::int32_t frames) noexcept {
        // One by one, so that it ends where next() would.
        for (; frames > 0 && m_left > 0; --frames) {
            next();
        }
    }

    // Returns the value now.
    [[nodiscard]] constexpr float now() const noexcept { return m_now; }

    // Returns where it goes, or stands.
    [[nodiscard]] constexpr float target() const noexcept { return m_target; }

    // Returns whether it is there.
    [[nodiscard]] constexpr bool still() const noexcept { return m_left == 0; }

private:
    float m_now;              // The value now.
    float m_target;           // Where it goes.
    float m_step = 0.0f;      // Its change a frame.
    std::int32_t m_left = 0;  // The frames it has left.
};

}  // namespace openrac::taunter
