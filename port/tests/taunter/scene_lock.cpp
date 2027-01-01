// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The arithmetic that keeps a scene's recording with its picture (taunter/control/scene_lock.h), in the
// reference simulation of the plan's chapter 21: ticks that come up to 2 ms late, a device that is heard
// some time after the mix, and no sound at all. The largest errors are those of the plan's table.

#include "taunter/control/scene_lock.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

#include "tests/check.h"

using namespace openrac::taunter;

namespace {

// What is simulated.
struct Case {
    const char* name = "";               // For what is printed.
    std::function<double(double)> rate;  // The ticks a second, by the second.
    double base = 60.0;                  // Those the game means to run.
    double video = 60'000.0 / 1001.0;    // Those its recordings were made for.
    double delay = 0.03;                 // The device's, in seconds.
    double drift = 0.0;                  // Its clock's error.
    double gap_at = 0.0;                 // When it is silent,
    double gap = 0.0;                    // and for how long.
    double length = 40.0;                // How long it all is.
};

// One quantum's result.
struct Point {
    double time = 0.0;   // When.
    double error = 0.0;  // By how much the sound was early, in seconds.
    double tempo = 1.0;  // The tempo.
};

constexpr double kQuantum = 0.005;

// Runs `what`. Returns every quantum.
std::vector<Point> simulate(const Case& what) {
    std::mt19937 random{1};
    std::uniform_real_distribution<double> late(0.0, 0.002);
    const auto ns = [](double seconds) {
        return static_cast<std::int64_t>(seconds * 1e9);
    };
    TickLine ticks;
    TempoLoop loop;
    std::vector<Point> points;
    std::vector<double> past;
    double next_tick = 0.0;
    double tick_time = late(random);
    double mixed = 0.0;
    std::int64_t index = 0;

    for (std::size_t q = 0; static_cast<double>(q) * kQuantum < what.length; ++q) {
        const double now = static_cast<double>(q) * kQuantum;

        // The ticks that have run by now.
        while (tick_time <= now) {
            ticks.tick(index++, ns(tick_time));
            next_tick += 1.0 / what.rate(next_tick);
            tick_time = next_tick + late(random);
        }

        past.push_back(mixed);
        const auto lag = static_cast<std::size_t>(what.delay / kQuantum);
        const double have = past.size() > lag ? past[past.size() - 1 - lag] : 0.0;
        const double error = have - std::max(0.0, ticks.ticks_at(ns(now - 0.02))) / what.video;
        const double usual = what.base / what.video;
        const double seen = ticks.rate() / what.video;
        const double rate = seen > 0.0 && std::abs(seen - usual) >= 0.01 ? seen : usual;
        const double tempo = loop.next({.error = error, .rate = rate, .seconds = kQuantum});
        const bool silent = now >= what.gap_at && now < what.gap_at + what.gap;

        mixed += silent ? 0.0 : tempo * kQuantum * (1.0 + what.drift);
        points.push_back({now, error, tempo});
    }

    return points;
}

// Returns the largest error of `points` from `from` to `to`, in milliseconds.
double largest(const std::vector<Point>& points, double from, double to = 1e9) {
    double most = 0.0;

    for (const Point& point : points) {
        // In that time.
        if (point.time >= from && point.time < to) {
            most = std::max(most, std::abs(point.error) * 1000.0);
        }
    }

    return most;
}

// The plan's table, for recordings made for `video` ticks a second in a game that means to run `base`.
void the_table(double base, double video) {
    const auto steady = [base](double) {
        return base;
    };
    const auto falls_to = [base](double rate) {
        return [base, rate](double time) {
            return time > 10.0 ? rate : base;
        };
    };

    // A case, the most it may be off by after 5 s (its start is not what it is about), and from which
    // second on it must be within so many milliseconds.
    struct Row {
        Case what;
        double largest;
        double settled_at;
        double settled;
    };

    const double slow = base * 5.0 / 6.0;
    const std::vector<Row> rows{
        {{.name = "steady, 90 s", .rate = steady, .length = 90.0}, 9.0, 5.0, 9.0},
        {{.name = "clock off by 200 ppm", .rate = steady, .drift = 2e-4, .length = 90.0},
         9.0,
         5.0,
         9.0},
        {{.name = "a sixth slower", .rate = falls_to(slow)}, 50.0, 13.0, 16.0},
        {{.name = "half as fast", .rate = falls_to(base / 2.0)}, 240.0, 14.0, 24.0},
        {{.name = "200 ms device", .rate = steady, .delay = 0.2}, 20.0, 5.0, 16.0},
        {{.name = "200 ms and a sixth slower", .rate = falls_to(slow), .delay = 0.2},
         80.0,
         14.0,
         20.0},
        {{.name = "60 ms of silence", .rate = steady, .gap_at = 10.0, .gap = 0.06},
         70.0,
         12.2,
         20.0},
        {{.name = "waves",
          .rate = [base, slow](
                      double time
                  ) { return (base + slow) / 2.0 + (base - slow) / 2.0 * std::sin(time); }},
         25.0,
         5.0,
         25.0},
    };

    for (const Row& row : rows) {
        Case what = row.what;

        what.base = base;
        what.video = video;
        const std::vector<Point> points = simulate(what);
        const double most = largest(points, 5.0);
        const double after = largest(points, row.settled_at);

        std::printf(
            "%5.2f of %5.2f, %-26s at the start %4.0f ms, then %4.0f at most, %4.0f from %4.1f s\n",
            base,
            video,
            row.what.name,
            largest(points, 0.0, 5.0),
            most,
            after,
            row.settled_at
        );
        CHECK(most <= row.largest);
        CHECK(after <= row.settled);
    }
}

// Checks that nothing swings: after a fall of the rate the tempo goes there and stays, but for the hundredth
// by which the measured rate moves with the ticks' lateness and for what it repays.
void no_swinging() {
    const std::vector<Point> points =
        simulate({.name = "", .rate = [](double time) { return time > 10.0 ? 50.0 : 60.0; }});
    constexpr double kRate = 50.0 * 1001.0 / 60'000.0;

    // From the second second after the fall.
    for (const Point& point : points) {
        if (point.time > 14.0) {
            CHECK(std::abs(point.tempo - kRate) < 0.025);
        }
    }
}

// Checks the line of ticks: smooth between them, held with the sound, afresh after a save state.
void the_line() {
    TickLine line;

    CHECK(line.last() == -1 && line.rate() == 0.0);

    // 60 a second, for a second.
    for (std::int64_t n = 0; n < 60; ++n) {
        line.tick(n, 1'000'000'000 + n * 16'666'667);
    }

    const std::int64_t last = 1'000'000'000 + 59 * 16'666'667;

    CHECK(std::abs(line.ticks_at(last) - 59.0) < 1e-6);
    CHECK(std::abs(line.ticks_at(last + 8'333'333) - 59.5) < 1e-3);
    CHECK(std::abs(line.ticks_at(last - 8'333'334) - 58.5) < 1e-3);
    // None came since.
    CHECK(line.ticks_at(last + 1'000'000'000) == 60.0);
    CHECK(std::abs(line.rate() - 60.0) < 0.01);

    // Held for a second: as if it had not passed.
    line.hold(1'000'000'000);
    CHECK(std::abs(line.ticks_at(last + 1'000'000'000) - 59.0) < 1e-6);
    line.tick(60, last + 1'000'000'000 + 16'666'667);
    CHECK(std::abs(line.rate() - 60.0) < 0.01);

    line.tick(7, last + 3'000'000'000);
    CHECK(line.last() == 7 && line.rate() == 0.0);
    CHECK(line.ticks_at(last) == 7.0);
}

// Checks the line through ticks that come unevenly, as games give them on a display of another rate: the rate
// and the place are those of the even ticks behind them, whenever they are asked for.
void uneven_ticks() {
    // How late the tick `n` is, in ms: every other one, one in five, in no order.
    const std::vector<std::function<double(int)>> kinds{
        [](int n) { return n % 2 == 0 ? 14.0 : 0.0; },
        [](int n) { return n % 5 == 0 ? 16.0 : 0.0; },
        [](int n) { return n * 7919 % 13 < 6 ? 16.0 : 0.0; },
    };

    for (const auto& late : kinds) {
        TickLine line;
        double rates = 0.0;
        double middle = 0.0;
        double worst = 0.0;

        // What it is late by on average belongs to it.
        for (int n = 0; n < 130; ++n) {
            middle += late(n) / 130.0;
        }

        for (int n = 0; n < 130; ++n) {
            const double due = n * 1000.0 / 60.0;

            line.tick(n, static_cast<std::int64_t>((due + late(n)) * 1e6) + 1'000'000'000);

            // Once there is a line.
            if (n < 30) {
                continue;
            }

            const double asked = due + late(n);
            const double place =
                line.ticks_at(static_cast<std::int64_t>(asked * 1e6) + 1'000'000'000);

            rates += line.rate() / 100.0;
            worst = std::max(worst, std::abs(place - (asked - middle) * 60.0 / 1000.0));
        }

        std::printf(
            "uneven ticks: %.2f a second on average, %.2f of a tick off at most\n", rates, worst
        );
        CHECK(std::abs(rates - 60.0) < 0.3 && worst < 0.25);
    }
}

}  // namespace

int main() {
    the_line();
    uneven_ticks();
    the_table(60.0, 60'000.0 / 1001.0);
    the_table(60.0, 60.0);
    the_table(50.0, 50.0);
    no_swinging();

    return openrac::test::result();
}
