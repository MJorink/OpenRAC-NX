// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The limiter at the very end of the mix: many loud sounds at once sum past full scale, and it
// turns them down instead of clipping them. It sees each frame a millisecond before it gives it out, and
// so is down before a peak arrives, in a line and not in a jump.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace openrac::taunter {

// How far it looks ahead, in frames: 1 ms. What is heard is so much later. START VALUE.
constexpr std::size_t kLookAhead = 48;

// A peak limiter: one gain for both sides, down in time to what keeps each frame under the ceiling, and
// back over kReleaseSeconds. Below the ceiling it changes nothing.
//
// The mixer thread's alone: process() neither locks, waits, allocates nor frees.
class Limiter {
public:
    // A little under full scale, so that the conversion to 16 bits never wraps.
    static constexpr float kCeiling = 0.98f;
    // The time in which the gain comes back to within 1/e.
    static constexpr float kReleaseSeconds = 0.08f;

    // One that looks `ahead` frames ahead, kLookAhead at most. With 0 it is down in
    // a jump, at the peak itself, and nothing is later: for an output that mixes as it is asked.
    explicit Limiter(std::size_t ahead = kLookAhead);

    // Limits `frames`, interleaved, `channels` samples each, 8 at most, in place: what comes out went in `ahead` frames
    // before. The loudest side counts for all.
    void process(std::span<float> frames, std::size_t channels = 2) noexcept;

    // What it did, for the log.
    struct Taken {
        std::size_t limited = 0;  // The frames turned down by more than a hundredth.
        float lowest = 1.0f;      // The lowest gain.
    };

    // Returns what it did since the last call.
    Taken take() noexcept;

private:
    // The places in the arrays below: the least power of two above kLookAhead.
    static constexpr std::size_t kPlaces = 64;
    // The most samples a frame has.
    static constexpr std::size_t kMostSides = 8;

    // Returns the gain for the frame that comes out now, `peak` being that of the one that goes in.
    float next_gain(float peak) noexcept;
    // Returns the lowest gain any of the frames inside needs, the new one's `needed` among them.
    float lowest(float needed) noexcept;

    std::size_t m_ahead;        // How far it looks ahead.
    float m_recover;            // The share of the way back that a frame goes.
    float m_gain = 1.0f;        // The gain now, before it is smoothed.
    std::uint64_t m_frame = 0;  // The frames that went in.
    std::array<float, kPlaces * kMostSides>
        m_inside{};                        // Those that did not come out yet, by m_frame.
    std::array<float, kPlaces> m_gains{};  // The last gains, by m_frame.
    double m_sum = 0.0;                    // Of the last m_ahead of them.
    std::size_t m_whole = 0;               // How many of the last ones were 1.
    // The frames inside that need a lower gain than every later one, the lowest first: each one's number
    // and gain. In a ring from m_first to m_last.
    std::array<std::pair<std::uint64_t, float>, kPlaces> m_low{};
    std::uint64_t m_first = 0;
    std::uint64_t m_last = 0;
    Taken m_taken;  // What it did since take().
};

// Writes `in`, 1 being full scale, to `out` as signed 16-bit samples, rounded and held to what those have.
void to_int16(std::span<const float> in, std::span<std::int16_t> out) noexcept;

}  // namespace openrac::taunter
