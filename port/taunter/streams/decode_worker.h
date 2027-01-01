// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads and decodes the recordings ahead of the mixer: one thread for all of them, kept for the whole
// run. It may wait, so it also writes what the game's thread has for the log (control/later_log.h). In a run that repeats it has nothing to do, and the game's thread does the same work itself.

#pragma once

#include <atomic>
#include <cstddef>
#include <semaphore>
#include <vector>

#include "common/joining_thread.h"
#include "taunter/api/types.h"
#include "taunter/control/later_log.h"
#include "taunter/control/spsc_queue.h"
#include "taunter/streams/track.h"

namespace openrac::taunter {

// The recordings that can wait for the worker to look at them for the first time.
constexpr std::size_t kNewTracks = 256;

// The worker. Its calls are the game thread's, and none waits for the thread, but for stop(), which is
// for whoever ends the program.
//
// Neither copyable nor movable. A track given to it stays until its Track::can_go() says so.
class DecodeWorker {
public:
    // Starts the thread, which reads from the disc `host` has, and between its reads writes the lines of `log`,
    // when there is one; it outlives this.
    explicit DecodeWorker(const Host& host, LaterLog* log = nullptr);

    ~DecodeWorker() { stop(); }

    DecodeWorker(const DecodeWorker&) = delete;
    DecodeWorker& operator=(const DecodeWorker&) = delete;

    // Has `track` read, on the thread; or with `at_once` right here, as far as its ring has room. One
    // that comes after stop(), or finds kNewTracks waiting, is marked as failed.
    void add(Track& track, bool at_once);
    // Fills the ring of every recording given at once, as the thread does for the others. For a run
    // that repeats, before each mix.
    void fill_here();
    // Has the thread go on with those given at once: nobody calls fill_here() any more.
    void hand_over();
    // Has the lines that wait in the log written soon: by the thread, or, after stop(), here. Once a tick.
    void look_at_log();
    // Ends the thread and waits for it: called before the program takes the disc away. Again does
    // nothing.
    void stop();

private:
    // Does one round over `tracks`, a piece each, those the mixer waits for first. Forgets the ones
    // that the game has given up. Returns whether another round has something to do at once.
    bool work(std::vector<Track*>& tracks);
    // The thread.
    void run();

    Host m_host;                          // The disc.
    LaterLog* const m_log;                // The game's lines for the log, or null. Its reader's.
    SpscQueue<Track*, kNewTracks> m_new;  // From the game's thread to the worker.
    std::vector<Track*> m_here;           // Those the game's thread fills itself.
    std::counting_semaphore<> m_wake{0};  // Released once for each new track, and by stop().
    std::atomic<bool> m_stop{false};      // True once the thread is to end. Atomic.
    std::atomic<bool> m_ended{false};     // True once it has. Atomic.
    JoiningThread m_thread;               // Last, so that it ends before the rest goes.
};

}  // namespace openrac::taunter
