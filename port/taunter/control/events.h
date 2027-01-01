// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the mixer thread tells the game thread: what has ended, the objects it is done with, and
// what went wrong. The game thread reads it before it answers the game, and once a tick.
//
// An event about something that lives must arrive: a sound has one to come, a stream one, an object
// lent one. The game's side keeps fewer of them alive than kEventsKept has slots for, so the queue
// cannot fill up with those. News for the log alone gives way when the game does not read.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "taunter/control/spsc_queue.h"
#include "taunter/streams/positions.h"

namespace openrac::taunter {

class LentObject;

// The events the queue holds, and of those the slots that the log's news leaves free: more than the
// lent objects (kMostLent), the scripts (512) and the streams together.
constexpr std::size_t kEventSlots = 4096;
constexpr std::size_t kEventsKept = 3072;

// What an event says.
enum class EventKind : std::uint8_t {
    Ended,  // The sound `handle` has ended in the mix, at `frame`.
    // The stream `handle` has ended in the mix, at `frame`, after `amount` recordings.
    StreamEnded,
    Retired,      // The mixer is done with `object`: LentObjects::take_back frees it.
    Unsupported,  // News: something the engine does not play, its kind in `amount`, id in `handle`.
    Underrun,     // News: `amount` frames of the stream `handle` were not ready in time.
};

// One event. Copied through the queue, so it is plain data.
struct Event {
    EventKind kind = EventKind::Ended;  // What it says.
    std::uint32_t handle = 0;           // The sound or stream it is about.
    std::int64_t frame = 0;             // The output frame at which it happened.
    std::uint32_t amount = 0;           // A number, as its kind has it.
    std::uint32_t epoch = 0;       // The last Reset's number: a handle may come again after one.
    LentObject* object = nullptr;  // The object it brings back; or null.
};

// The queue from the mixer thread to the game thread.
//
// Neither copyable nor movable. send() is the mixer's and neither locks, waits, allocates nor
// frees; read() is the game thread's; lost() is for either.
class EventQueue {
public:
    // Sends `event`. News is counted as lost instead once only kEventsKept slots are free.
    void send(const Event& event) noexcept;
    // Takes the oldest event into `event`. Returns false when there is none.
    [[nodiscard]] bool read(Event& event) noexcept;

    // Returns the events that did not get in, since the start.
    [[nodiscard]] std::uint64_t lost() const noexcept {
        // A number for the log: nothing else is read by it.
        return m_lost.load(std::memory_order_relaxed);
    }

    // Returns how far each stream is: the mixer writes it, the game's thread reads it.
    [[nodiscard]] StreamPositions& positions() noexcept { return m_positions; }

private:
    SpscQueue<Event, kEventSlots> m_queue;  // The mixer writes, the game thread reads.
    std::atomic<std::uint64_t> m_lost{0};   // Atomic; the mixer adds, any thread reads.
    StreamPositions m_positions;            // Beside the queue: only the newest counts.
};

}  // namespace openrac::taunter
