// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The output with its threads: one that mixes ahead at the device's pace, and one that opens and closes
// devices, which can take most of a second. The device brings its own. What they do is in output_core.h.

#pragma once

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

#include "common/joining_thread.h"
#include "taunter/output/output_core.h"

namespace openrac::taunter {

// The program's output. Made and destroyed by the game's thread, whose calls never wait for a device.
//
// Neither copyable nor movable. The engine's timeline and what `render` uses outlive it.
class Output {
public:
    // Starts the threads. The device is opened by one of them: there may be sound a moment later.
    explicit Output(OutputParts parts);
    // Ends them, and closes the device.
    ~Output();
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    // Has it all rest, as for a phone's app in the background, or go on. When this returns the device may still be
    // closing; after that neither thread wakes until it goes on. Any thread.
    void rest(bool resting);

    // Returns what there is to ask of it, from any thread.
    [[nodiscard]] OutputCore& core() noexcept { return *m_core; }

private:
    // The two threads.
    void mix();
    void tend();

    const std::function<void()> m_ask_priority;  // OutputParts::ask_priority.
    std::unique_ptr<OutputCore> m_core;          // What they do.
    std::atomic<bool> m_stop{false};             // True once they are to end. Atomic.
    std::mutex m_mutex;                          // For the waits; nobody holds it while he works.
    std::condition_variable m_wake;              // Ends them.
    JoiningThread m_worker;                      // Opens and closes devices.
    JoiningThread m_mixer;                       // Mixes. Last, so that it ends first.
};

}  // namespace openrac::taunter
