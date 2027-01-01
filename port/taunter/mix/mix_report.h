// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the mix did over ten seconds of sound, for the log (OPENRAC_AUDIO_STATS): the rendering thread
// counts, the game's thread writes the line.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/control/later_log.h"
#include "taunter/control/spsc_queue.h"

namespace openrac::taunter {

// The count. Neither copyable nor movable. Without the switch it counts nothing.
class MixReport {
public:
    MixReport();

    // ---- The rendering thread's. Neither locks, waits, allocates nor frees ----

    // What there is in the mix at one moment.
    struct Content {
        std::size_t voices = 0;   // The voices that play.
        std::size_t streams = 0;  // The recordings.
        std::size_t sounds = 0;   // The scripts, their releases included.
    };

    // Counts `mix`, interleaved, and what was in it.
    void count(std::span<const float> mix, const Content& content) noexcept;
    // Counts what a limiter did to it: the frames it turned down, and the lowest gain.
    void count_limited(std::size_t frames, float lowest) noexcept;

    // ---- The game's thread's ----

    // Adds a line to `log` for each ten seconds that are over. `calls` gives the most sound calls in one tick,
    // and is asked only when there is one to write.
    template <typename Calls>
    void write(LaterLog& log, const Calls& calls) {
        // Mostly none.
        while (const Stretch* const stretch = m_over.front()) {
            write(log, *stretch, calls());
            m_over.pop();
        }
    }

private:
    // Some seconds of the mix.
    struct Stretch {
        std::uint64_t frames = 0;   // The frames counted.
        float peak = 0.0f;          // The loudest sample.
        double squares = 0.0;       // The samples' squares together.
        Content most;               // The most of each at once.
        std::uint64_t limited = 0;  // The frames a limiter turned down.
        float lowest = 1.0f;        // Its lowest gain.
    };

    // Adds the line.
    static void write(LaterLog& log, const Stretch& stretch, std::uint32_t calls);

    const bool m_on;               // OPENRAC_AUDIO_STATS.
    Stretch m_now;                 // What is being counted. The rendering thread's.
    SpscQueue<Stretch, 4> m_over;  // What is over, to the game's thread.
};

}  // namespace openrac::taunter
