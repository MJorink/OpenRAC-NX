// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Keeps a scene's recording with its picture. The games start one and then only count ticks; so whatever
// parts the two stays to the scene's end. The game's ticks may not be changed, so the recording follows
// them: it plays a little faster or slower, until what leaves the speaker now is what the picture on the
// screen needs (the plan's chapter 13).
//
// Here is the arithmetic alone: when the ticks ran, how far the picture is, and at what tempo a recording
// plays for it. Who plays it is streams/stream_player.h.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace openrac::taunter {

// How a recording is made slower or faster than by a hair: the choice of the listening test (T4.6), here
// and nowhere else.
enum class Slowing : std::uint8_t {
    Stretch,   // Its pitch stays (dsp/stretch.h).
    Resample,  // Its pitch goes with it, as on a tape.
};
constexpr Slowing kSlowing = Slowing::Stretch;

// The ticks the game ran, by the mixer's time, which stands still while the sound is held: then the game
// stands too, and neither gets ahead of the other.
//
// A value type; the mixer thread's. Nothing here locks, waits, allocates or frees.
class TickLine {
public:
    // Notes that tick `index` was to run at `time_ns`, or did when it was far too late. The next index is one higher; one that is not starts anew.
    void tick(std::int64_t index, std::int64_t time_ns) noexcept;

    // The sound was held for `ns`: what is noted counts as so much later.
    void hold(std::int64_t ns) noexcept { m_held += ns; }

    // Returns the ticks run by `time_ns`, smooth: on the straight line through those of the last quarter of a
    // second. Ticks often come in pairs, or one late and the next at once, and the picture and the ear are
    // to have the middle of it. Between the last one and a tick after it when none has come since.
    [[nodiscard]] double ticks_at(std::int64_t time_ns) const noexcept;

    // Returns the ticks a second on that line, or 0 when there were too few to tell.
    [[nodiscard]] double rate() const noexcept { return m_rate; }

    // Returns the last tick's index; -1 for none.
    [[nodiscard]] std::int64_t last() const noexcept { return m_last; }

private:
    // Lays the line through the last ticks.
    void fit() noexcept;

    // The ticks kept: more than half a second at 60.
    static constexpr std::size_t kKept = 64;

    // Returns when tick `index`, one that is kept, ran.
    [[nodiscard]] std::int64_t time_of(std::int64_t index) const noexcept {
        return m_times[static_cast<std::size_t>(index) % kKept] + m_held;
    }

    std::array<std::int64_t, kKept> m_times{};  // By index, less what was held by then.
    std::int64_t m_first = 0;                   // The first index kept.
    std::int64_t m_last = -1;                   // And the last.
    std::int64_t m_held = 0;                    // All that was held.
    double m_rate = 0.0;                        // The line's ticks a second; 0 for no line.
    double m_at_newest = 0.0;                   // The line's ticks at the last tick's time.
};

// The control loop: from how far the sound is early to the tempo it plays at. A value type.
class TempoLoop {
public:
    // What a quantum of the loop goes by.
    struct Input {
        double error = 0.0;    // By how many seconds the sound is early; below 0 late.
        double rate = 1.0;     // Seconds of the recording the picture goes through in a second.
        double seconds = 0.0;  // The quantum's length.
        bool trusted = true;   // Whether the error is known at all.
    };

    // Goes on by a quantum. Returns the recording's tempo in it, 1 being its own.
    double next(const Input& input) noexcept;

    // Returns the tempo.
    [[nodiscard]] double tempo() const noexcept { return m_tempo; }

    // Returns whether the tempo is so far from 1 that its pitch may not go with it.
    [[nodiscard]] bool stretches() const noexcept { return m_stretches; }

private:
    double m_tempo = 1.0;      // The tempo now.
    double m_calm = 0.0;       // For how many seconds it was nearly 1, and the error small.
    bool m_stretches = false;  // stretches()'s.
};

// An error larger than this is not caught up but jumped over: 1 s. START VALUE.
constexpr double kJumpSeconds = 1.0;
// How far from 1 a tempo may be without its pitch being kept: less than 4 cents. START VALUE; a little over
// the plan's 0.002, which is just what a game of 60 ticks and recordings of 59.94 have while a small error is
// corrected.
constexpr double kPlainTempo = 0.0022;

}  // namespace openrac::taunter
