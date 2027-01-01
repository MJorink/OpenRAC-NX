// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Has the mixer's thread go before the others, on each system in its own way.

#pragma once

#include <functional>

namespace openrac::taunter {

// While this lives, the system runs its thread before the game's and the graphics driver's, as it does a
// device's own. Where it may not, nothing changes. Made and destroyed on the one thread.
//
// Neither copyable nor movable.
class AudioPriority {
public:
    // Raises it. `other_way` is called when the system refuses, for a program that knows whom else to ask;
    // it may be empty, and may wait.
    explicit AudioPriority(const std::function<void()>& other_way = {});
    // Gives back what a system counts.
    ~AudioPriority();
    AudioPriority(const AudioPriority&) = delete;
    AudioPriority& operator=(const AudioPriority&) = delete;

private:
#if defined(_WIN32)
    void* m_library = nullptr;  // The scheduler's library, while m_task is there.
    void* m_task = nullptr;     // What it gave for this thread; else null.
#endif
};

}  // namespace openrac::taunter
