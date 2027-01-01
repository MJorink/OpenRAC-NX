// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The reverb as the console's sound processor makes it, written from its public description (psx-spx, "SPU Reverb
// Formula" and "SPU Reverb Registers") in floats: two lines a side that come back to themselves, four taps on them, and
// two all-passes. It runs at 24 kHz, and nothing in it gets louder than 1, as in 16 bits. What a type sounds like is
// libsd's table, which is the same on the discs of all four games.
//
// The description has the second line come back from the other side. In libsd's table and on the console it comes back
// from its own, so the two sides never meet: measured in PCSX2, whose reverb this gives to its last bits
// (docs/taunter/PROGRESS.md, T6.2).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace openrac::taunter {

// One type's reverb. Made on the game thread; nothing it does afterwards allocates.
class ReverbNetwork {
public:
    // Makes the reverb of libsd's `type`, 1 to 9, silent. `delay`, 0 to 127, is the length of the lines of the echo and
    // the delay type.
    ReverbNetwork(std::int32_t type, std::int32_t delay);

    // Sets how much of an echo comes back, 0 to 127; the echo and the delay type's alone.
    void set_feedback(std::int32_t feedback) noexcept;

    // Returns the next frame at 48 kHz, left and right, from what is sent.
    std::array<float, 2> run(const std::array<float, 2>& sent) noexcept;

private:
    // Where a side's lines are written and read, in frames of 24 kHz into the ring, and its taps.
    struct Side {
        std::size_t first_in = 0;   // The first line is written here,
        std::size_t first_out = 0;  // and comes back from here.
        std::size_t second_in = 0;  // The second one, the same.
        std::size_t second_out = 0;
        std::array<std::size_t, 4> taps{};   // What is heard of them.
        std::array<std::size_t, 2> blurs{};  // The all-passes.
    };

    // A half-band filter, from 48 to 24 kHz or back, for a pair of sides. It is the console's, which documents it:
    // every other weight is 0.
    class HalfBand {
    public:
        // The weights that are not 0, from the outside in; the one in the middle is a half.
        static constexpr std::size_t kPairs = 10;
        // The frames it looks at.
        static constexpr std::size_t kFrames = 39;

        // Takes the next frame.
        void put(const std::array<float, 2>& frame) noexcept;
        // Returns what the weights but the middle one make of the last frames.
        [[nodiscard]] std::array<float, 2> outer() const noexcept;
        // Returns the frame in the middle.
        [[nodiscard]] std::array<float, 2> middle() const noexcept;

    private:
        // Each is there twice, a filter's length apart, so that the last ones are always in a row.
        std::array<std::array<float, 2>, kFrames * 2> m_frames{};
        std::size_t m_at = 0;  // Where the next goes, and where the oldest is.
    };

    // Returns the ring's place `offset`, which moves on by one each frame.
    [[nodiscard]] float& at(std::size_t offset) noexcept {
        const std::size_t place = m_base + offset;

        return m_ring[place < m_ring.size() ? place : place - m_ring.size()];
    }

    // Returns the next frame at 24 kHz.
    std::array<float, 2> step(const std::array<float, 2>& sent) noexcept;
    // Takes `x` into the line written at `in`, with what comes back from `out`.
    void feed(float x, std::size_t in, std::size_t out) noexcept;

    std::vector<float> m_ring;             // Every line, one behind the other.
    std::size_t m_base = 0;                // Where the ring begins now.
    std::array<Side, 2> m_sides{};         // Left and right.
    std::array<std::size_t, 2> m_blurs{};  // The all-passes' lengths.
    std::array<float, 2> m_blur_gains{};   // And their gains.
    std::array<float, 4> m_tap_gains{};    // The taps'.
    float m_soften = 0.0f;                 // The low-pass on what goes into a line; 1 for none.
    float m_wall = 0.0f;                   // What is left of what comes back.
    HalfBand m_down;                       // What is sent, on its way to 24 kHz.
    HalfBand m_up;                         // And back.
    bool m_second = false;                 // True for the second of two frames, which has no step.
    std::array<float, 2> m_later{};        // What that one gives.
};

}  // namespace openrac::taunter
