// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Independent pieces of one job run on a few threads kept for it: the mobys' poses of a tick, each
// a pure function of the game's memory, which on a phone's slow cores cost milliseconds one after
// another. The calling thread works too and waits for the rest; the results are the same as one
// thread's, only sooner. A machine with two threads or fewer runs everything on the caller; the
// Switch, which reports none, keeps one helper on a core of its own (parallel.cpp, pool_plan).

#pragma once

#include <cstddef>
#include <functional>
#include <utility>

namespace openrac::parallel {

// Runs body(i) for each i in [0, count), on the calling thread and the pool's threads, in no set
// order, and returns when every one has returned. The first exception one threw is thrown here
// once all have finished. Any thread may call it: while one call has the pool, another (from a
// second thread, or from inside a body) runs its pieces on its own caller.
void for_each(std::size_t count, const std::function<void(std::size_t)>& body);

// The asynchronous jobs there can be at once: one in each place. The threads take Poses first.
enum class Place { Poses, TerrainHides };

// One asynchronous job (start): the pool's threads run its pieces while its owner does other work.
// Move-only, for one thread at a time: the one that started it, or one it was handed to, joins or drops it. Dropped without a join, it
// is cancelled: the pieces nobody took are left out, the ones being run are waited for, and what
// they threw is lost; after that nothing of the job's runs or reads any more.
class Pending {
public:
    Pending() = default;
    Pending(Pending&& other) noexcept
        : m_active(std::exchange(other.m_active, false)), m_place(other.m_place) {}
    Pending& operator=(Pending&& other) noexcept {
        if (this != &other) {
            cancel();
            m_active = std::exchange(other.m_active, false);
            m_place = other.m_place;
        }
        return *this;
    }
    Pending(const Pending&) = delete;
    Pending& operator=(const Pending&) = delete;
    ~Pending() { cancel(); }

    // Whether the job is still to be joined.
    explicit operator bool() const { return m_active; }
    void cancel() noexcept;

private:
    friend Pending start(std::size_t count, std::function<void(std::size_t)> body, Place place);
    friend void join(Pending& pending);
    bool m_active = false;
    Place m_place = Place::Poses;
};

// Hands body(i) for each i in [0, count) to the pool's threads and returns at once; the caller runs
// none of them before join. One such job at a time in a place: a second start before the first is joined or
// dropped throws std::logic_error. for_each goes on working beside it (the threads take its pieces
// when they are free). Allocates nothing when `body` fits std::function's own storage.
[[nodiscard]] Pending start(
    std::size_t count, std::function<void(std::size_t)> body, Place place = Place::Poses
);

// Whether a started job is still to be joined or dropped.
bool started(Place place = Place::Poses);

// Runs the pieces no thread has taken yet on the caller, waits for the ones being run, and throws
// the first exception one threw. Without helper threads it runs them all. Nothing when `pending`
// holds no job.
void join(Pending& pending);

// The threads beside the caller: up to three, two fewer than the machine has (the game's and the
// render thread's own), 0 on two threads or fewer; on the Switch one, on a core of its own.
std::size_t workers();

}  // namespace openrac::parallel
