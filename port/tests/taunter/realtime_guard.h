// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Fails a test when a thread does what the mixer's may not: use the heap, take a lock, log, touch a
// file, throw, or call the system. Such a call can take as long as another thread or the disc
// likes, and the player hears a gap. StandInMixer holds a guard for each quantum, so every test of
// the core is watched. It is all in the tests: a build of the port has none of it.
//
// What is caught, by what each system lets a program see:
//
// - Everywhere, also under a sanitizer: operator new and delete, which the test program has its own.
// - Windows, x64 (realtime_guard_windows.cpp): every call that leaves the program. Each function it
//   takes from a DLL, the C and C++ libraries included, gets a small piece of code before it that
//   looks at the thread, but for a list of harmless ones: copying memory, mathematics, the time.
// - Linux with glibc (realtime_guard_linux.cpp): malloc and its kind, the locks of pthread, the
//   first use of a function's static value, files and streams, sleeping, and throwing, by functions
//   of the same names in the test program. What else a thread could ask the kernel is caught in
//   realtime.cpp, where the kernel itself refuses it.
//
// A log line is caught three times: it is formatted on the heap, takes the log's lock, and is
// written to a stream.

#pragma once

#include <cstdint>

namespace openrac::test {

// What a guarded thread did.
enum class Fault : std::uint8_t {
    None,    // Nothing it may not.
    Heap,    // Allocated or freed.
    Lock,    // Took a lock, or waited for one.
    File,    // Used a stream or a file; the log does.
    Throw,   // Threw an exception.
    Wake,    // Woke a thread that waited: a call to the system, which itself does not wait.
    System,  // Called anything else outside the program.
};

// Watches its thread for as long as it lives. When it goes and the thread has done something it may
// not, it says what and ends the program with 1.
//
// One inside another watches on.
class RealtimeGuard {
public:
    // Watches for everything but `allowed`: the game's thread, which may not wait for the mixer, uses
    // the heap as it likes, and who may do that may wake other threads.
    explicit RealtimeGuard(Fault allowed = Fault::None) noexcept;
    ~RealtimeGuard();
    RealtimeGuard(const RealtimeGuard&) = delete;
    RealtimeGuard& operator=(const RealtimeGuard&) = delete;

    // Returns the first thing the thread has done, and forgets it all: for the tests of the guard
    // itself.
    static Fault take_fault() noexcept;

private:
    bool m_outer;           // True when the thread was watched already.
    Fault m_outer_allowed;  // What it was allowed then.
};

// Notes that this thread did `fault` by calling `name`, which is kept; nothing on one that is not
// watched. For the parts of the guard.
void note_fault(Fault fault, const char* name) noexcept;

}  // namespace openrac::test
