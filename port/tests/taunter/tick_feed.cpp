// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The feed between ticks that mix their own sound and the device (taunter/output/tick_feed.h): it plays every
// frame in order, goes with a device whose clock is off, and neither a late tick nor a heap of them clicks.

#include "taunter/output/tick_feed.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <vector>

#include "tests/check.h"

using namespace openrac::taunter;

namespace {

constexpr double kRate = 48'000.0;
constexpr double kPitch = 220.0;
// The most a 220 Hz sine changes from frame to frame at half volume, with a little for a faster pace; a
// fade over 48 frames adds up to 1/48.
constexpr double kStep = 0.5 * 2.0 * std::numbers::pi * kPitch / kRate * 1.02;

// A feed, the sine its ticks push and what came out on the left side.
struct Run {
    std::unique_ptr<TickFeed> feed = std::make_unique<TickFeed>();
    std::int64_t pushed = 0;
    std::vector<float> heard;

    // One tick's frames: 801 or 800, as at 59.94 a second.
    void tick() {
        const std::int64_t frames = pushed % 5 < 4 ? 801 : 800;
        std::vector<float> block;

        for (std::int64_t n = 0; n < frames; ++n) {
            const double at = static_cast<double>(pushed + n) * kPitch / kRate;
            const auto value = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * at));

            block.push_back(value);
            block.push_back(-value);
        }

        feed->push(block, Layout::Stereo);
        pushed += frames;
    }

    void ask(std::int64_t frames) {
        std::vector<float> block(static_cast<std::size_t>(frames) * 2);

        feed->pull(block, Layout::Stereo);

        for (std::size_t n = 0; n < block.size(); n += 2) {
            CHECK(std::abs(block[n] + block[n + 1]) < 1e-6f);
            heard.push_back(block[n]);
        }
    }

    // Ticks and a device that is `speed` times as fast, for `seconds`.
    void play(double seconds, double speed) {
        double device = 0.0;
        double game = 0.0;

        for (double now = 0.0; now < seconds; now += 0.001) {
            if (now >= game) {
                tick();
                game += 1001.0 / 60'000.0;
            }

            if (now >= device) {
                ask(240);
                device += 0.005 / speed;
            }
        }
    }

    // The largest jump between two frames from `first` on.
    [[nodiscard]] double jump(std::size_t first) const {
        double most = 0.0;

        for (std::size_t n = std::max<std::size_t>(first, 1); n < heard.size(); ++n) {
            most = std::max(most, static_cast<double>(std::abs(heard[n] - heard[n - 1])));
        }

        return most;
    }

    // The frames of silence from `first` on, in runs a sine does not have.
    [[nodiscard]] std::size_t silent(std::size_t first) const {
        std::size_t count = 0;

        for (std::size_t n = first + 1; n < heard.size(); ++n) {
            count += heard[n] == 0.0f && heard[n - 1] == 0.0f ? 1u : 0u;
        }

        return count;
    }
};

// Nothing is lost, doubled or late when both keep the same time.
void check_steady() {
    Run run;

    run.play(10.0, 1.0);

    const std::size_t second = 48'000;

    CHECK(run.silent(second / 5) == 0);
    CHECK(run.jump(second / 5) <= kStep);
    // At 60 instead of 59.94 a second it would be empty by now.
    CHECK(run.heard.size() > 9 * second);
}

// A device's clock is never the computer's: a tenth of a per cent is a bad one.
void check_drift() {
    for (const double speed : {0.999, 1.001}) {
        Run run;

        run.play(120.0, speed);
        CHECK(run.silent(48'000) == 0);
        CHECK(run.jump(48'000) <= kStep);
    }
}

// No tick for a while: silence, then the sound again, and no click on the way.
void check_hitches() {
    Run run;

    run.play(1.0, 1.0);
    run.ask(9'600);
    CHECK(run.heard.back() == 0.0f);

    // All of them at once.
    for (int n = 0; n < 15; ++n) {
        run.tick();
    }

    run.play(1.0, 1.0);
    CHECK(run.jump(1) <= 0.06);
    CHECK(std::ranges::any_of(run.heard.end() - 480, run.heard.end(), [](float value) {
        return value > 0.4f;
    }));
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    check_steady();
    check_drift();
    check_hitches();

    return openrac::test::result();
}
