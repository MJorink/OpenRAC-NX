// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The pool of common/parallel.h: every piece run once, calls one after another reusing the
// threads, none and one piece, and an exception thrown by a piece thrown again by the call.

#include <atomic>
#include <cstddef>
#include <stdexcept>
#include <thread>
#include <vector>

#include "check.h"
#include "common/parallel.h"

namespace {

namespace parallel = openrac::parallel;

void each_once() {
    for (int round = 0; round < 200; ++round) {
        const std::size_t count = static_cast<std::size_t>(round % 37);
        std::vector<std::atomic<int>> runs(count);
        parallel::for_each(count, [&](std::size_t i) { runs[i].fetch_add(1); });
        bool once = true;
        for (const auto& r : runs) {
            once = once && r.load() == 1;
        }
        CHECK(once);
    }
}

void results_in_place() {
    std::vector<std::size_t> squares(1000);
    parallel::for_each(squares.size(), [&](std::size_t i) { squares[i] = i * i; });
    bool right = true;
    for (std::size_t i = 0; i < squares.size(); ++i) {
        right = right && squares[i] == i * i;
    }
    CHECK(right);
}

void rethrows() {
    std::atomic<int> ran{0};
    bool caught = false;
    try {
        parallel::for_each(64, [&](std::size_t i) {
            ran.fetch_add(1);
            if (i == 17) {
                throw std::runtime_error("piece 17");
            }
        });
    } catch (const std::runtime_error&) {
        caught = true;
    }
    CHECK(caught);
    CHECK(ran.load() == 64);  // the others still ran
    // And the pool still works after it.
    std::atomic<int> after{0};
    parallel::for_each(10, [&](std::size_t) { after.fetch_add(1); });
    CHECK(after.load() == 10);
}

// A call from inside a piece (the pool is busy with the outer call) runs on its own caller, and
// every piece of both runs once.
void nested() {
    std::vector<std::atomic<int>> outer(12);
    std::vector<std::atomic<int>> inner(12 * 9);
    parallel::for_each(outer.size(), [&](std::size_t i) {
        outer[i].fetch_add(1);
        parallel::for_each(9, [&](std::size_t k) { inner[i * 9 + k].fetch_add(1); });
    });
    bool once = true;
    for (const auto& r : outer) once = once && r.load() == 1;
    for (const auto& r : inner) once = once && r.load() == 1;
    CHECK(once);
}

// Two threads calling at once (the game's and the render worker's): one has the threads, the
// other runs alone; neither loses or repeats a piece.
void concurrent() {
    std::vector<std::atomic<int>> a(5000), b(5000);
    std::thread other([&] {
        for (int round = 0; round < 20; ++round) {
            parallel::for_each(b.size() / 20, [&](std::size_t i) { b[round * (b.size() / 20) + i].fetch_add(1); });
        }
    });
    for (int round = 0; round < 20; ++round) {
        parallel::for_each(a.size() / 20, [&](std::size_t i) { a[round * (a.size() / 20) + i].fetch_add(1); });
    }
    other.join();
    bool once = true;
    for (const auto& r : a) once = once && r.load() == 1;
    for (const auto& r : b) once = once && r.load() == 1;
    CHECK(once);
}

// Many short calls, as a tick's poses are (OPENRAC_POOL_STATS counts them when set).
void many_calls() {
    std::atomic<std::size_t> total{0};
    for (int round = 0; round < 400; ++round) {
        parallel::for_each(180, [&](std::size_t) { total.fetch_add(1); });
    }
    CHECK(total.load() == 400u * 180u);
}

// An asynchronous job (start, join): each piece once, its body on the threads while the caller does
// something else, and the next job reusing the storage of the last.
void async_each_once() {
    for (int round = 0; round < 300; ++round) {
        const std::size_t count = static_cast<std::size_t>(round % 41);
        std::vector<std::atomic<int>> runs(count);
        auto pending = parallel::start(count, [&](std::size_t i) { runs[i].fetch_add(1); });
        CHECK(static_cast<bool>(pending));
        if (round % 3 == 0) {
            std::this_thread::yield();
        }
        parallel::join(pending);
        CHECK(!pending);
        parallel::join(pending);  // nothing left: nothing done
        bool once = true;
        for (const auto& r : runs) once = once && r.load() == 1;
        CHECK(once);
    }
}

// Joined before any piece ran (the join runs what no thread took), and after every one did.
void async_early_and_late() {
    const std::thread::id caller = std::this_thread::get_id();
    std::atomic<int> ran{0}, own{0};
    const auto body = [&](std::size_t) {
        ran.fetch_add(1);
        own.fetch_add(std::this_thread::get_id() == caller ? 1 : 0);
    };
    auto early = parallel::start(500, body);
    parallel::join(early);
    CHECK(ran.load() == 500);

    ran = own = 0;
    auto late = parallel::start(50, body);
    if (parallel::workers() == 0) {
        CHECK(ran.load() == 0);  // no thread: nothing before the join
        parallel::join(late);
        CHECK(own.load() == 50);
    } else {
        while (ran.load() != 50) std::this_thread::yield();
        parallel::join(late);
        CHECK(own.load() == 0);
    }
    CHECK(ran.load() == 50);
}

void async_rethrows() {
    std::atomic<int> ran{0};
    bool caught = false;
    auto pending = parallel::start(64, [&](std::size_t i) {
        ran.fetch_add(1);
        if (i == 17) throw std::runtime_error("piece 17");
    });
    try {
        parallel::join(pending);
    } catch (const std::runtime_error&) {
        caught = true;
    }
    CHECK(caught);
    CHECK(ran.load() == 64);
    // The error went with its job.
    auto after = parallel::start(8, [&](std::size_t) { ran.fetch_add(1); });
    parallel::join(after);
    CHECK(ran.load() == 72);
}

// Jobs in different places run beside each other, and one can be joined by another thread.
void async_places() {
    for (int round = 0; round < 200; ++round) {
        std::atomic<int> poses{0}, hides{0};
        auto first = parallel::start(20, [&](std::size_t) { poses.fetch_add(1); });
        auto second = parallel::start(
            5, [&](std::size_t) { hides.fetch_add(1); }, parallel::Place::TerrainHides
        );
        CHECK(parallel::started() && parallel::started(parallel::Place::TerrainHides));
        std::thread other([moved = std::move(second)]() mutable { parallel::join(moved); });
        parallel::join(first);
        CHECK(poses.load() == 20);
        other.join();
        CHECK(hides.load() == 5);
        CHECK(!parallel::started() && !parallel::started(parallel::Place::TerrainHides));
    }
}

// A second start before the join is refused and leaves the first job whole; dropped, a job runs no
// piece after its owner is gone, and the next one starts.
void async_one_at_a_time_and_dropped() {
    std::atomic<int> ran{0};
    auto first = parallel::start(100, [&](std::size_t) { ran.fetch_add(1); });
    bool refused = false;
    try {
        [[maybe_unused]] auto second = parallel::start(1, [](std::size_t) {});
    } catch (const std::logic_error&) {
        refused = true;
    }
    CHECK(refused);
    CHECK(parallel::started());
    parallel::Pending moved = std::move(first);
    CHECK(!first);
    parallel::join(moved);
    CHECK(ran.load() == 100);
    CHECK(!parallel::started());

    for (int round = 0; round < 200; ++round) {
        std::vector<int> alive(200, 0);
        {
            auto dropped = parallel::start(alive.size(), [&](std::size_t i) { ++alive[i]; });
            if (round % 2 == 0) std::this_thread::yield();
        }
        bool at_most_once = true;
        for (const int n : alive) at_most_once = at_most_once && n <= 1;
        CHECK(at_most_once);
    }
}

// for_each goes on beside an asynchronous job, from its owner and from another thread.
void async_beside_for_each() {
    for (int round = 0; round < 100; ++round) {
        std::vector<std::atomic<int>> a(300), b(300), c(300);
        auto pending = parallel::start(a.size(), [&](std::size_t i) { a[i].fetch_add(1); });
        std::thread other([&] { parallel::for_each(b.size(), [&](std::size_t i) { b[i].fetch_add(1); }); });
        parallel::for_each(c.size(), [&](std::size_t i) { c[i].fetch_add(1); });
        other.join();
        parallel::join(pending);
        bool once = true;
        for (const auto* v : {&a, &b, &c}) {
            for (const auto& r : *v) once = once && r.load() == 1;
        }
        CHECK(once);
    }
}

}  // namespace

int main() {
    CHECK(parallel::workers() <= 3);
    each_once();
    results_in_place();
    rethrows();
    nested();
    concurrent();
    many_calls();
    async_each_once();
    async_early_and_late();
    async_rethrows();
    async_places();
    async_one_at_a_time_and_dropped();
    async_beside_for_each();
    return openrac::test::result();
}
