// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The clock of what is heard (taunter/output/clock.h) on positions as bad as systems give them: it never goes
// back, and three seconds after a device began it is right to two milliseconds.

#include "taunter/output/clock.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>

#include "tests/check.h"

using namespace openrac::taunter;

namespace {

constexpr std::int64_t kMs = 1'000'000;
constexpr std::int64_t kSecond = 1'000 * kMs;
// Some time of day: far from 0, as the steady clock's is.
constexpr std::int64_t kStart = 700'000 * kSecond;

// What a made-up device says.
struct Device {
    double speed = 1.0;                              // Its clock against time.
    double delay_ms = 40.0;                          // From its being given a frame to the speaker.
    std::function<double(std::int64_t n)> noise_ms;  // What is added to its position number n.
    std::int64_t every = 10 * kMs;                   // How often it says it.
    std::function<double(double seconds)> silence_ms = {};  // How long it has stood still by then.
};

// How a clock did on it.
struct Outcome {
    double worst_ms = 0.0;  // The largest error after three seconds.
    double back = 0.0;      // By how much it ever went back, in frames.
};

// Runs a clock on `device` for `seconds`, reading it every millisecond.
Outcome run(const Device& device, double seconds) {
    HeardClock clock;
    Outcome outcome;
    double last = -1e9;
    std::int64_t said = 0;

    // The frame leaving the speaker at `ns` after the start.
    const auto truth = [&](std::int64_t ns) {
        const double at = static_cast<double>(ns) / 1e9;
        const double still = device.silence_ms ? device.silence_ms(at) / 1000.0 : 0.0;

        return ((at - still) * device.speed - device.delay_ms / 1000.0) * 48'000.0;
    };

    for (std::int64_t ns = 0; ns < static_cast<std::int64_t>(seconds * 1e9); ns += kMs) {
        // The device says something, a little before it is read.
        if (ns / device.every > said && truth(ns) > 0.0) {
            said = ns / device.every;
            const double noise = device.noise_ms ? device.noise_ms(said) * 48.0 : 0.0;
            const auto handed = static_cast<std::int64_t>(truth(ns) + device.delay_ms * 48.0);

            clock.observe(
                {static_cast<std::int64_t>(truth(ns) + noise), kStart + ns, Trust::Reported},
                handed + 480,
                kStart + ns + kMs / 3
            );
        }

        // Not yet.
        if (clock.trust() == Trust::None) {
            continue;
        }

        const double frame = clock.frame_at(kStart + ns + kMs / 2);

        outcome.back = std::max(outcome.back, last - frame);
        last = frame;

        if (ns > 3 * kSecond) {
            outcome.worst_ms =
                std::max(outcome.worst_ms, std::abs(frame - truth(ns + kMs / 2)) / 48.0);
        }
    }

    return outcome;
}

// Checks noise of every kind.
void noise() {
    std::mt19937 random(1);
    const auto even = [&](double most) {
        return (static_cast<double>(random() % 20'001) / 10'000.0 - 1.0) * most;
    };

    // A name for the report, and the device.
    const std::pair<const char*, Device> kDevices[]{
        {"none", {}},
        {"5 ms either way", {.noise_ms = [&](std::int64_t) { return even(5.0); }}},
        {"5 ms, 200 ms of delay",
         {.delay_ms = 200.0, .noise_ms = [&](std::int64_t) { return even(5.0); }}},
        {"in steps of 10 ms", {.noise_ms = [](std::int64_t n) { return n % 2 == 0 ? 2.5 : -2.5; }}},
        {"5 ms, the clock 500 ppm fast",
         {.speed = 1.0005, .noise_ms = [&](std::int64_t) { return even(5.0); }}},
        {"5 ms, the clock 500 ppm slow",
         {.speed = 0.9995, .noise_ms = [&](std::int64_t) { return even(5.0); }}},
        {"one in ten 300 ms off",
         {.noise_ms = [&](std::int64_t n) { return n % 10 == 3 ? 300.0 : even(2.0); }}},
        {"one in ten 150 ms back",
         {.delay_ms = 200.0,
          .noise_ms = [&](std::int64_t n) { return n % 10 == 3 ? -150.0 : even(2.0); }}},
        {"said once in 50 ms",
         {.noise_ms = [&](std::int64_t) { return even(3.0); }, .every = 50 * kMs}},
    };

    for (const auto& [name, device] : kDevices) {
        const Outcome outcome = run(device, 60.0);

        std::printf("%-32s %.2f ms at most after 3 s\n", name, outcome.worst_ms);
        CHECK(outcome.worst_ms < 2.0);
        CHECK(outcome.back <= 0.0);
    }
}

// Checks a device that stood still for 60 ms, as after an underrun: the clock stands still too rather than
// going back, and is right again within three seconds.
void a_gap() {
    const auto gap = [](double at) {
        return std::clamp((at - 10.0) * 1000.0, 0.0, 60.0);
    };
    HeardClock clock;
    double last = 0.0;
    double worst_after = 0.0;

    for (std::int64_t ns = 100 * kMs; ns < 20 * kSecond; ns += 10 * kMs) {
        const double at = static_cast<double>(ns) / 1e9;
        const double truth = (at * 1000.0 - gap(at) - 40.0) * 48.0;

        clock.observe(
            {static_cast<std::int64_t>(truth), kStart + ns, Trust::Reported},
            static_cast<std::int64_t>(truth) + 1920,
            kStart + ns
        );
        const double frame = clock.frame_at(kStart + ns);

        CHECK(frame >= last);
        last = frame;

        if (at > 13.1) {
            worst_after = std::max(worst_after, std::abs(frame - truth) / 48.0);
        }
    }

    CHECK(worst_after < 10.0);
}

// Checks what cannot be: a position past what was given, one more than a second behind, one without trust.
// And that a clock nobody feeds is not trusted for long.
void what_cannot_be() {
    HeardClock clock;

    clock.observe({1'000, kStart, Trust::Reported}, 500, kStart);
    CHECK(clock.trust() == Trust::None);
    clock.observe({1'000, kStart + 1, Trust::Reported}, 60'000, kStart + 1);
    CHECK(clock.trust() == Trust::None);
    clock.observe({1'000, kStart + 2, Trust::None}, 2'000, kStart + 2);
    CHECK(clock.trust() == Trust::None);
    clock.observe({1'000, kStart + 3, Trust::BufferOnly}, 2'000, kStart + 3);
    CHECK(clock.trust() == Trust::BufferOnly);
    CHECK(std::abs(clock.device_seconds() - 1'000.0 / 48'000.0) < 1e-4);
    clock.observe({1'000, kStart + 3, Trust::BufferOnly}, 2'000, kStart + 3 * kSecond);
    CHECK(clock.trust() == Trust::None);

    // Another device: its frames begin again.
    clock.observe({90'000, kStart + 4 * kSecond, Trust::Reported}, 91'000, kStart + 4 * kSecond);
    CHECK(clock.trust() == Trust::Reported);
    clock.restart();
    clock.observe({480, kStart + 5 * kSecond, Trust::Reported}, 1'000, kStart + 5 * kSecond);
    CHECK(std::abs(clock.frame_at(kStart + 5 * kSecond) - 480.0) < 1e-6);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    noise();
    a_gap();
    what_cannot_be();

    return openrac::test::result();
}
