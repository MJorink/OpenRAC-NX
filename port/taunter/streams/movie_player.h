// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer's half of a movie's sound: what the movie's player pushes (control/movie_feed.h) goes onto the
// movies' bus as it is, and after each quantum it says how far it is.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/control/spsc_queue.h"
#include "taunter/dsp/ramp.h"
#include "taunter/mix/bus.h"
#include "taunter/mix/mixer.h"

namespace openrac::taunter {

// How far a movie's sound was at a frame of the mix.
struct MovieMark {
    std::int64_t frame = 0;   // The mix's frame.
    std::int64_t played = 0;  // The movie's frames played by then, of all that were ever pushed.
};

// The sound. push(), queued(), cut() and take_mark() are the movie's thread's, the game's; mix() and note()
// the mixer thread's. Nothing here locks, waits, allocates or frees.
//
// Neither copyable nor movable; large, so on the heap.
class MoviePlayer {
public:
    // Plays with the gain `gain`: the library's rule (LibraryRules::movie).
    explicit MoviePlayer(float gain = 1.0f) : m_scale(gain / 32'768.0f) {}

    // The frames it holds: twice the reserve a movie keeps (program/movie_clock.h), and a power of two.
    static constexpr std::int64_t kRoom = 16'384;

    // ---- The movie's thread ----

    // Adds `frames`, interleaved stereo at 48 kHz. Returns how many frames there was room for.
    std::size_t push(std::span<const std::int16_t> frames) noexcept;

    // Has what was pushed and is not played be left out, from the mixer's next quantum on.
    void cut() noexcept { m_cut.store(pushed(), std::memory_order_release); }

    // Returns the frames pushed so far, and those of them that wait.
    [[nodiscard]] std::int64_t pushed() const noexcept {
        return m_written.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::int64_t queued() const noexcept {
        return pushed() - m_read.load(std::memory_order_acquire);
    }

    // Takes the oldest mark into `mark`. Returns false when there is none.
    bool take_mark(MovieMark& mark) noexcept;

    // ---- The mixer's thread ----

    // Leaves out what cut() says, whose next frames fade out on that bus. Before the buses are mixed, so that the fade
    // begins where the sound ends.
    void leave_out(Mixer& mixer) noexcept;
    // Adds the next `frames` frames to the movies' bus of `mixer`, with a short fade where there are none.
    // Nothing when no movie plays.
    void mix(Mixer& mixer, std::size_t frames) noexcept;
    // Notes where it is at the mix's frame `frame`.
    void note(std::int64_t frame) noexcept;

private:
    // Returns the sample of side `side` of the frame `frame` as loud as it plays, 1 being full scale.
    [[nodiscard]] float sample(std::int64_t frame, std::size_t side) const noexcept {
        return static_cast<float>(m_samples[static_cast<std::size_t>(frame % kRoom) * 2 + side])
               * m_scale;
    }

    const float m_scale;  // From 16 bits to full scale, and the gain.
    std::array<std::int16_t, static_cast<std::size_t>(kRoom) * 2> m_samples{};  // Used in turn.
    alignas(kCacheLine) std::atomic<std::int64_t> m_written{0};  // Stored by the movie's thread.
    std::atomic<std::int64_t> m_cut{0};                       // The same: up to where not to play.
    alignas(kCacheLine) std::atomic<std::int64_t> m_read{0};  // Stored by the mixer's.
    SpscQueue<MovieMark, 1024> m_marks;  // To the movie's thread, one a quantum: five seconds.
    Ramp m_level{0.0f};                  // 1 while there are frames, 0 while not. The mixer's.
};

}  // namespace openrac::taunter
