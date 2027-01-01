// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A made-up playback device in made-up time, with the core behind it, for what depends on when
// things happen: nothing here waits, no thread runs, and every run is the same. The device takes
// its frames a request at a time, as real ones do. The mixer fills the ring in one of two ways: by
// the timeline, or as before Taunter, whenever there is room.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "taunter/control/events.h"
#include "taunter/control/lanes.h"
#include "taunter/control/registry.h"
#include "taunter/control/timeline.h"
#include "tests/taunter/stand_in_mixer.h"

namespace openrac::test {

// The made-up time of day in nanoseconds; one for the program, as the real one. One thread's.
inline std::int64_t g_time_ns = 1'000'000'000;

// Returns it, for the timeline.
inline std::int64_t made_up_time() noexcept {
    return g_time_ns;
}

// A millisecond, and a second.
inline constexpr std::int64_t kMs = 1'000'000;
inline constexpr std::int64_t kSecond = 1'000 * kMs;

// Returns the ring a device with requests of `period` frames gets: one request and 4 ms for the
// mixer to be late in, which for Windows' 10 ms is the ring to begin with.
constexpr std::int64_t ring_for(std::int64_t period) {
    return std::max(taunter::kRingFrames, period + 192);
}

// How the ring is filled.
enum class Filled : std::uint8_t {
    ByTheTimeline,    // At the timeline's pace, and commands act at its frames.
    WhenThereIsRoom,  // 20 ms ahead, right after each request; commands act at the next quantum.
};

// The device, its ring, the mixer that fills it, and the game's registry. One thread's; large, so
// on the heap.
class FakeDevice {
public:
    // A device that takes `period` frames a request.
    FakeDevice(Filled filled, std::int64_t period) : m_filled(filled) {
        open(period);
        m_registry.set_unheard(&unheard, this);
        // The first request finds the ring filled.
        fill();
    }

    // Lets `ns` pass: the device asks, the mixer mixes.
    void pass(std::int64_t ns) {
        const std::int64_t until = g_time_ns + ns;

        // To the next request, or the mixer's next look at the clock, whichever comes first.
        while (g_time_ns < until) {
            g_time_ns = std::min({until, m_next_request, m_next_look});

            // The device's.
            if (g_time_ns == m_next_request) {
                request();
            }

            // The mixer looks every half a millisecond, and later when it is held up.
            if (g_time_ns == m_next_look) {
                m_next_look += kMs / 2 + (late ? late() : 0);
                fill();
            }
        }
    }

    // Puts another device in this one's place, which asks for `period` frames, for the first time
    // after `wait_ns`. Until then a timer takes the frames, or, without `timer`, nobody.
    void replace(std::int64_t period, std::int64_t wait_ns, bool timer) {
        // The timer takes 10 ms at a time.
        if (timer) {
            open(480);
        } else {
            m_next_request = g_time_ns + wait_ns;
        }

        pass(wait_ns);
        open(period);
    }

    // The computer sleeps: the time of day goes on, and nothing else does.
    void sleep(std::int64_t ns) {
        g_time_ns += ns;
        m_opened += ns;
        m_next_request += ns;
        m_next_look += ns;
    }

    // Returns the frame that leaves the ring now, between the requests too: the frames of a request
    // leave one after the other.
    [[nodiscard]] std::int64_t playing() const {
        return m_before + (g_time_ns - m_asked) * 6 / 125'000;
    }

    // Returns the frames mixed.
    [[nodiscard]] std::int64_t mixed() const { return m_mixed; }

    // Returns the frames the device did not get in time.
    [[nodiscard]] std::int64_t missing() const { return m_missing; }

    // Returns the most quanta mixed at one look.
    [[nodiscard]] std::int64_t most_at_once() const { return m_most_at_once; }

    // Returns the frames at which sound began after a hundredth of a second of silence or more,
    // since the last call.
    std::vector<std::int64_t> take_starts() { return std::exchange(m_starts, {}); }

    // Returns the game's side.
    [[nodiscard]] taunter::Registry& registry() { return m_registry; }

    // Returns the mixer's side.
    [[nodiscard]] StandInMixer& mixer() { return m_mixer; }

    // The game is held: the mix is silence.
    bool held = false;
    // How much later than it should the mixer looks at the clock, in nanoseconds; empty for never.
    std::function<std::int64_t()> late;

private:
    // Returns the frames mixed and not taken yet, as an output does.
    static std::size_t unheard(void* self) {
        const auto* device = static_cast<const FakeDevice*>(self);

        return static_cast<std::size_t>(device->m_mixed - device->m_taken);
    }

    // Starts a device that asks for `period` frames at a time, now for the first time.
    void open(std::int64_t period) {
        m_period = period;
        m_requests = 0;
        m_opened = g_time_ns;
        m_next_request = g_time_ns;
        m_lanes.timeline().set_ring(ring_for(period));

        // The first mix comes before the first request, which gives the line.
        if (m_filled == Filled::ByTheTimeline && m_mixed == 0) {
            m_lanes.timeline().follow(0, g_time_ns);
        }
    }

    // The device takes a request's frames.
    void request() {
        m_before = m_taken;
        m_asked = g_time_ns;

        // The frame that leaves the ring now is the first of these.
        if (m_filled == Filled::ByTheTimeline) {
            m_lanes.timeline().follow(m_taken, g_time_ns);
        }

        const std::int64_t there = std::min(m_period, m_mixed - m_taken);

        m_missing += m_period - there;
        m_taken += there;
        ++m_requests;
        // From the count, so that the rounding does not add up.
        m_next_request = m_opened + (m_requests * m_period * 125'000 + 5) / 6;

        // As it frees the room.
        if (m_filled == Filled::WhenThereIsRoom) {
            fill();
        }
    }

    // Mixes what is to be mixed now.
    void fill() {
        std::int64_t quanta = 0;

        // As before Taunter: while a quantum fits in 20 ms, or in a request and a quantum.
        if (m_filled == Filled::WhenThereIsRoom) {
            const std::int64_t target =
                std::max<std::int64_t>(960, (m_period + 240 + 239) / 240 * 240);

            quanta = (target - (m_mixed - m_taken)) / taunter::kQuantumFrames;
        } else {
            quanta = m_lanes.timeline().quanta_due(m_lanes.mixed_to());
        }

        m_most_at_once = std::max(m_most_at_once, quanta);

        // One at a time.
        for (std::int64_t n = 0; n < quanta; ++n) {
            m_mixer.render(m_quantum, held);
            note_starts();
            m_mixed += taunter::kQuantumFrames;
        }
    }

    // Looks for the frames in the quantum at which sound begins.
    void note_starts() {
        // The left side.
        for (std::size_t n = 0; n < m_quantum.size(); n += 2) {
            // Silent.
            if (m_quantum[n] == 0.0f) {
                ++m_silent;
                continue;
            }

            // It begins here.
            if (m_silent >= 480) {
                m_starts.push_back(m_mixed + static_cast<std::int64_t>(n / 2));
            }

            m_silent = 0;
        }
    }

    Filled m_filled;                                  // How the ring is filled.
    taunter::CommandLanes m_lanes{&made_up_time};     // From the registry to the mixer.
    taunter::EventQueue m_events;                     // And back.
    StandInMixer m_mixer{m_lanes, m_events};          // The mixer thread's side.
    taunter::Registry m_registry{m_lanes, m_events};  // The game thread's.
    // The last quantum mixed.
    std::vector<float> m_quantum = std::vector<float>(std::size_t{taunter::kQuantumFrames} * 2);

    std::int64_t m_period = 0;             // The frames of a request.
    std::int64_t m_requests = 0;           // The requests since the device was opened.
    std::int64_t m_opened = 0;             // When it was.
    std::int64_t m_next_request = 0;       // When it asks next.
    std::int64_t m_next_look = g_time_ns;  // When the mixer looks at the clock next.
    std::int64_t m_mixed = 0;              // The frames mixed.
    std::int64_t m_taken = 0;              // The frames the device has taken.
    std::int64_t m_before = 0;             // Those before its last request.
    std::int64_t m_asked = g_time_ns;      // When that was.
    std::int64_t m_missing = 0;            // The frames it did not get.
    std::int64_t m_most_at_once = 0;       // The most quanta mixed at one look.
    std::int64_t m_silent = 480;           // The silent frames up to now, in a row.
    std::vector<std::int64_t> m_starts;    // Where sound began.
};

}  // namespace openrac::test
