// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The guard's record of its thread, and the program's operator new and delete (realtime_guard.h).

#include "tests/taunter/realtime_guard.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <utility>

namespace openrac::test {
namespace {

// True while a RealtimeGuard lives on this thread. Constants at the start, all of them: a value that
// had to be made would call the library.
constinit thread_local bool tls_watched = false;
// What the thread may do all the same.
constinit thread_local Fault tls_allowed = Fault::None;
// The first thing the thread did since it was last asked, and by which call.
constinit thread_local Fault tls_fault = Fault::None;
constinit thread_local const char* tls_name = "";

}  // namespace

void note_fault(Fault fault, const char* name) noexcept {
    const bool allowed =
        fault == tls_allowed || (fault == Fault::Wake && tls_allowed == Fault::Heap);

    // The first one says the most: what follows is often its doing.
    if (tls_watched && !allowed && tls_fault == Fault::None) {
        tls_fault = fault;
        tls_name = name;
    }
}

RealtimeGuard::RealtimeGuard(Fault allowed) noexcept
    : m_outer(std::exchange(tls_watched, true)),
      m_outer_allowed(std::exchange(tls_allowed, allowed)) {}

RealtimeGuard::~RealtimeGuard() {
    tls_allowed = m_outer_allowed;

    // The one around it goes on, and will say it.
    if (m_outer) {
        return;
    }

    tls_watched = false;

    // At once, and on whichever thread it is: a test cannot forget to ask.
    if (tls_fault != Fault::None) {
        std::fprintf(stderr, "this thread may not call %s\n", tls_name);
        std::fflush(stderr);
        std::_Exit(1);
    }
}

Fault RealtimeGuard::take_fault() noexcept {
    return std::exchange(tls_fault, Fault::None);
}

}  // namespace openrac::test

namespace {

// Allocates `size` bytes, noted. Throws std::bad_alloc when there is no memory, as the library's
// own.
void* allocate(std::size_t size) {
    openrac::test::note_fault(openrac::test::Fault::Heap, "operator new");
    void* const memory = std::malloc(size != 0 ? size : 1);

    // None left.
    if (memory == nullptr) {
        throw std::bad_alloc();
    }

    return memory;
}

// Frees `memory`, noted.
void release(void* memory) noexcept {
    openrac::test::note_fault(openrac::test::Fault::Heap, "operator delete");
    std::free(memory);
}

}  // namespace

// The program's own, from which the array and the nothrow forms take theirs. Those of types aligned
// beyond the usual stay the library's, and call malloc's kind.
void* operator new(std::size_t size) {
    return allocate(size);
}

void operator delete(void* memory) noexcept {
    release(memory);
}

// The sized form does the same.
void operator delete(void* memory, std::size_t /*size*/) noexcept {
    release(memory);
}
