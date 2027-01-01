// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The commands to the mixer thread. Each thread that sends has a lane of its own, so that no sender
// waits for another or for the mixer; the mixer takes what is there at the start of each quantum and
// lets it act in one order: by output frame, then by lane, then as it was sent.
//
// A full lane loses nothing that matters: the sender keeps what the mixer will have to do
// (waiting_commands.h) and sends it first the next time.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "taunter/control/commands.h"
#include "taunter/control/spsc_queue.h"
#include "taunter/control/timeline.h"
#include "taunter/control/waiting_commands.h"

namespace openrac::taunter {

// The threads that send commands, in the order in which commands of one frame act. Each sends on
// its own lane alone, and calls that lane's tick() itself.
enum class LaneId : std::uint8_t {
    // The game's own calls, and the host program's on its thread. Registry::tick() ticks it.
    Game,
    // The port's menu: the same thread, also while the menu holds the game. Ticked once a picture.
    Menu,
    // The voice chat's worker, a thread of its own. Ticked once a round of its loop.
    Voice,
};

// The lanes there are.
constexpr std::size_t kLanes = 3;
// The commands a lane holds for the mixer: over a hundred ticks of the busiest level
// (docs/taunter/GATE.md, Peaks).
constexpr std::size_t kLaneSlots = 4096;

// How far past what is mixed a command's frame may be, in frames: 100 ms. A command waits for its
// frame, and so does what its lane was given after it; a wrong frame, from before the clock was set
// anew say, must not hold a stop back for longer than this. A frame meant for now is a quantum or two
// ahead. START VALUE.
constexpr std::int64_t kMostAhead = 4800;

// One thread's way to the mixer. Its sender calls all of it, except where CommandLanes reads.
//
// Neither copyable nor movable. The sender's side may allocate; the mixer's never does.
class CommandLane {
public:
    // A lane to the mixer that says in `mixed_to` how far it has come, by the clock of `timeline`;
    // both outlive it.
    CommandLane(const std::atomic<std::int64_t>& mixed_to, const Timeline& timeline)
        : m_mixed_to(mixed_to),
          m_timeline(timeline) {}

    // Sends `command`, after all this lane was given before. A frame before the last command's
    // counts as that one's, so that sending order holds within a lane; one more than kMostAhead past
    // what is mixed counts as that far.
    void send(Command command);
    // Sends `action` for the frame a command sent now acts at (Timeline). All that is sent between
    // two calls of tick() acts at the first one's frame, as long as that is not mixed yet: a sound
    // and what the same tick then sets of it begin together.
    void send(const Action& action);
    // Once a tick: sends what a full lane kept back, and lets the next action have a frame of its
    // own.
    void tick();
    // Sends what a full lane kept back, as send() and tick() do. Returns true when nothing waits
    // any more.
    bool flush();
    // Returns how many commands had to wait since the last call, for the log.
    std::uint64_t take_delayed();

    // Returns the lent objects of commands that waited and are not needed any more: the mixer never
    // sees them. For LentObjects::take_back.
    std::vector<LentObject*> take_dropped() { return m_waiting.take_dropped(); }

    // Returns how many commands wait for room.
    [[nodiscard]] std::size_t waiting() const { return m_waiting.size(); }

private:
    friend class CommandLanes;

    const std::atomic<std::int64_t>& m_mixed_to;  // CommandLanes' own; the mixer stores it.
    const Timeline& m_timeline;                   // CommandLanes' own.

    SpscQueue<Command, kLaneSlots> m_queue;  // To the mixer; the sender writes, the mixer reads.
    WaitingCommands m_waiting;               // What did not fit; the sender's.
    std::int64_t m_last_frame = 0;           // The last command's frame; the sender's.
    std::uint64_t m_delayed = 0;             // The commands that had to wait; the sender's.
    // The frame of the actions sent since tick(), once there is one; the sender's.
    std::optional<std::int64_t> m_together;
};

// Every lane, and the mixer's side of them.
//
// Neither copyable nor movable. Each sender uses its own lane; begin() and next() are the mixer
// thread's, and neither locks, waits, allocates nor frees.
class CommandLanes {
public:
    // Lanes whose senders read the time from `clock`: the steady clock, but for tests.
    explicit CommandLanes(Timeline::Clock clock) : m_timeline(clock) {}

    CommandLanes() = default;

    // Returns the clock the senders and the mixer go by.
    [[nodiscard]] Timeline& timeline() { return m_timeline; }

    // Returns the lane of `id`, for that thread alone.
    CommandLane& lane(LaneId id) { return m_lanes[static_cast<std::size_t>(id)]; }

    // Returns the frame up to which the mixer has mixed, the quantum it is at included. Any thread.
    [[nodiscard]] std::int64_t mixed_to() const noexcept {
        // Who sees this count also sees what the mixer thread did before it: the output counts a
        // chunk as unheard before its render, and Registry::heard_to subtracts that.
        return m_mixed_to.load(std::memory_order_acquire);
    }

    // Starts a quantum that ends before frame `end`, never before the last one's: next() gives the
    // commands of the frames before it that are in the lanes now. What is sent from now on waits for
    // the next quantum, so that the order does not depend on when the mixer looks.
    void begin(std::int64_t end) noexcept;
    // Takes the quantum's next command into `command`. Returns false when there is none left.
    //
    // A command that comes late has a frame before the quantum: it acts at the quantum's start.
    [[nodiscard]] bool next(Command& command) noexcept;

private:
    std::atomic<std::int64_t> m_mixed_to{0};  // Atomic; the mixer stores it, any thread reads.
    Timeline m_timeline;                      // The senders' clock, and the mixer's.
    std::array<CommandLane, kLanes> m_lanes{
        CommandLane(m_mixed_to, m_timeline),
        CommandLane(m_mixed_to, m_timeline),
        CommandLane(m_mixed_to, m_timeline)
    };  // By LaneId.
    // The quantum's: each lane's count of commands at its start, and its end. The mixer's.
    std::array<std::uint64_t, kLanes> m_written{};
    std::int64_t m_end = 0;
};

}  // namespace openrac::taunter
