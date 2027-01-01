// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The output on a device that fails in every way one can (taunter/output/output_core.h): late, silent, lost,
// not to be opened, too fast and too slow; the ring that grows and shrinks with it; and the game's sound
// going on meanwhile. All in made-up time (made_up_device.h).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <vector>

#include "tests/check.h"
#include "tests/taunter/made_up_device.h"

using namespace openrac;
using namespace openrac::taunter;
using test::kMs;
using test::kSecond;
using test::MadeUpDevice;
using test::MadeUpOutput;

namespace {

// What a device got, looked at frame by frame.
struct Heard {
    std::int64_t in_order = 0;  // Frames that are the last one's next.
    std::int64_t skipped = 0;   // Places where frames are missing.
    std::int64_t again = 0;     // Places where one comes a second time, or an earlier one.
    std::int64_t silent = 0;    // Frames of silence.
    float steepest = 0.0f;      // The largest step, as a share of the loudest.
};

// Looks at what was got from place `from` on. Within a fade the numbers are smaller, and count as neither.
Heard look(std::span<const float> got, std::size_t from = 0) {
    Heard heard;
    float last = got[from];
    float whole = last;
    const float loudest = std::ranges::max(got.subspan(from));

    for (std::size_t n = from + 1; n < got.size(); ++n) {
        const float frame = got[n];

        heard.silent += frame == 0.0f ? 1 : 0;

        // A step from or to silence would be a click. The numbers are up to millions; a fade's step is a
        // 240th of them.
        heard.steepest = std::max(heard.steepest, std::abs(frame - last) / loudest);

        // Whole frames only: what a fade makes of one is no whole number but by chance.
        if (frame == last + 1.0f) {
            ++heard.in_order;
            whole = frame;
        } else if (last == whole && frame > last + 1.0f) {
            ++heard.skipped;
        } else if (frame != 0.0f && last == whole && frame <= last && frame > last * 0.997f) {
            ++heard.again;
        }

        last = frame;
    }

    return heard;
}

// Checks a device that does all as it should: every frame once and in order, the ring as large as it began,
// and every command the same time from the speaker.
void a_good_device() {
    for (const std::int64_t period : {128, 256, 480, 960, 1920}) {
        MadeUpOutput output({}, [&](MadeUpDevice& device) { device.period = period; });

        output.pass(kSecond);
        const std::size_t settled = output.device->got.size();
        std::int64_t least = MadeUpDevice::kNever;
        std::int64_t most = 0;

        output.pass(20 * kSecond, [&] {
            // From now to a command's frame, once the line has settled.
            const std::int64_t ahead =
                output.timeline.frame_now(output.mixed) - output.timeline.leaving();

            least = std::min(least, ahead);
            most = std::max(most, ahead);
        });

        const Heard heard = look(output.device->got, settled);
        const OutputHealth health = output.core->take_health();

        CHECK(heard.silent == 0 && heard.skipped == 0 && heard.again == 0);
        CHECK(heard.in_order > 950'000);
        CHECK(health.underruns == 0 && health.reopens == 0);
        CHECK(output.core->ring_frames() == std::max<std::int64_t>(672, period + 192));
        CHECK(least == most && least == output.core->ring_frames() + kQuantumFrames);
        CHECK(output.core->heard().trust() == Trust::Reported);
    }
}

// Checks requests that come up to so many milliseconds late: a few are what the ring is for; more make it
// grow, step by step, until it is enough; after a minute of calm it shrinks again, never below its start.
void a_late_device() {
    std::mt19937 random(1);
    int worst_ms = 3;
    MadeUpOutput output({}, [&](MadeUpDevice& device) {
        device.late = [&](std::int64_t) {
            return static_cast<std::int64_t>(random() % 1000) * worst_ms * 1000;
        };
    });

    output.pass(30 * kSecond);
    CHECK(output.core->take_health().underruns == 0);
    CHECK(output.core->ring_frames() == 672);

    // The mixer, held up by the computer for as long, now and then.
    output.mixer_late = [&] {
        return random() % 200 == 0 ? static_cast<std::int64_t>(random() % 25) * kMs : 0;
    };
    output.pass(60 * kSecond);
    const OutputHealth health = output.core->take_health();
    const std::int64_t grown = output.core->ring_frames();

    CHECK(health.underruns > 0 && health.underruns < 12);
    CHECK(grown > 672 && grown <= 2880);
    output.pass(30 * kSecond);
    CHECK(output.core->take_health().underruns <= 2);

    // It clicks at none of them.
    CHECK(look(output.device->got, 48'000).steepest < 0.02f);
    CHECK(look(output.device->got, 48'000).again == 0);

    // Calm again: a step a minute.
    output.mixer_late = {};
    output.pass(61 * kSecond);
    CHECK(output.core->ring_frames() <= grown - 480 || output.core->ring_frames() == 672);
    output.pass(400 * kSecond);
    CHECK(output.core->ring_frames() == 672 && output.core->take_health().underruns == 0);
}

// Checks a device that asks for nothing any more: it is opened again after 1.5 s, then after twice that each
// time, up to 30 s; and what the game hears of its sounds goes on all along.
void a_silent_device() {
    MadeUpOutput output;

    output.pass(5 * kSecond);
    const int before = output.device->opened;

    output.device->silent = true;
    const std::int64_t from = output.mixed;
    std::vector<std::int64_t> waits;
    std::int64_t last = test::g_time_ns;
    int opened = before;

    output.pass(200 * kSecond, [&] {
        if (output.device->opened != opened) {
            opened = output.device->opened;
            waits.push_back((test::g_time_ns - last) / kMs);
            last = test::g_time_ns;
        }
    });

    // Each within a look of the worker, a tenth of a second.
    CHECK(waits.size() >= 7);
    std::int64_t expected = 1500;

    for (const std::int64_t wait : waits) {
        CHECK(wait >= expected - 20 && wait <= expected + 220);
        expected = std::min<std::int64_t>(expected * 2, 30'000);
    }

    // The mix went on at its rate, but for the time in which a device that says nothing was believed.
    const std::int64_t mixed = output.mixed - from;

    CHECK(mixed > 199 * 48'000 && mixed < 202 * 48'000);
    CHECK(output.core->unheard_frames() < 2'000);

    // It asks again as it is opened the next time, and plays on without a gap.
    output.device->silent = false;
    output.pass(35 * kSecond);
    const std::size_t back = output.device->got.size();

    output.pass(10 * kSecond);
    CHECK(look(output.device->got, back).in_order > 470'000);
    CHECK(look(output.device->got, back).silent == 0);
}

// Checks a device that vanishes and is there again at once, and one that cannot be opened for a while: the
// timer goes on, and what comes back fades in where the game is by then.
void a_lost_device() {
    MadeUpOutput output;

    output.pass(5 * kSecond);
    output.device->is_lost = true;
    output.pass(kSecond);
    CHECK(output.device->opened == 2 && output.core->playing());
    CHECK(output.core->take_health().reopens == 1);
    output.pass(3 * kSecond);
    CHECK(output.core->heard().trust() == Trust::Reported);

    // Gone for ten seconds.
    output.device->broken = true;
    output.device->is_lost = true;
    const std::int64_t from = output.mixed;

    output.pass(10 * kSecond);
    CHECK(!output.core->playing() && !output.core->why_not().empty());
    CHECK(std::abs(output.mixed - from - 480'000) < 1'000);
    CHECK(output.core->unheard_frames() < 1'500);
    CHECK(output.core->heard().trust() == Trust::None);
    const std::size_t gone = output.device->got.size();

    output.device->broken = false;
    output.pass(20 * kSecond);
    CHECK(output.core->playing() && output.core->why_not().empty());
    const Heard heard = look(output.device->got, gone);

    // It is where the game is, not where it was, and begins without a click.
    CHECK(output.device->got.back() > static_cast<float>(from + 480'000));
    CHECK(heard.again == 0 && heard.steepest < 0.02f && heard.in_order > 200'000);
}

// Checks devices whose clock is not the computer's: the mixer follows them, with nothing missing and
// nothing piling up, for ten minutes. Then ones that are far off, as if at a wrong rate.
void a_device_with_its_own_clock() {
    for (const double off : {-0.0005, -0.0002, 0.0002, 0.0005, -0.01, 0.01, -0.08}) {
        MadeUpOutput output({}, [&](MadeUpDevice& device) { device.speed = 1.0 + off; });

        output.pass(60 * kSecond);
        (void)output.core->take_health();
        std::size_t most = 0;

        output.pass(600 * kSecond, [&] { most = std::max(most, output.core->unheard_frames()); });

        const OutputHealth health = output.core->take_health();

        CHECK(health.underruns == 0 && health.reopens == 0);

        // Right to the millisecond for a clock there can be.
        if (std::abs(off) < 0.001) {
            CHECK(output.core->ring_frames() == 672 && most < 672 + 2 * 240 + 48);
        } else {
            CHECK(most < 9'600);
        }
    }
}

// Checks one asked for by its name: the default in its place while it is not there, and it as soon as it is.
void a_chosen_device() {
    MadeUpOutput output(
        {}, [](MadeUpDevice& device) { device.names_now = {"headphones"}; }, "headphones"
    );

    output.pass(2 * kSecond);
    CHECK(output.device->name == "headphones");
    output.device->names_now.clear();
    output.device->is_lost = true;
    output.pass(2 * kSecond);
    CHECK(output.device->name == "the default" && output.core->playing());
    output.pass(20 * kSecond);
    const int opened = output.device->opened;

    output.device->names_now = {"headphones"};
    output.pass(6 * kSecond);
    CHECK(output.device->name == "headphones" && output.device->opened == opened + 1);
}

// Checks an output without a ring, as on a phone: each request is mixed as it comes, and there is a timer
// while there is no device.
void no_ring() {
    MadeUpOutput output(0);

    output.pass(5 * kSecond);
    const std::size_t settled = output.device->got.size();

    CHECK(!output.timeline.running() && output.core->unheard_frames() == 0);
    output.pass(5 * kSecond);
    CHECK(look(output.device->got, settled).in_order > 230'000);
    CHECK(look(output.device->got, settled).skipped == 0);
    output.device->broken = true;
    output.device->is_lost = true;
    const std::int64_t from = output.mixed;

    output.pass(4 * kSecond);
    CHECK(output.timeline.running() && std::abs(output.mixed - from - 192'000) < 1'500);
    output.device->broken = false;
    output.pass(10 * kSecond);
    CHECK(output.core->playing() && !output.timeline.running());
}

// Checks a computer that sleeps for an hour: the time asleep is left out, and it plays at once after it.
void a_sleep() {
    MadeUpOutput output;

    output.pass(5 * kSecond);
    const std::int64_t from = output.mixed;

    // The device slept too, and goes on where it was.
    output.sleep(3600 * kSecond);
    output.pass(10 * kSecond);
    CHECK(output.mixed - from < 12 * 48'000);
    CHECK(output.core->playing());
    const std::size_t back = output.device->got.size();

    output.pass(5 * kSecond);
    CHECK(look(output.device->got, back).silent == 0);
}

// Checks an app in the background for a while, with a ring and without: the device is closed and nothing is mixed, that
// time is left out, and it plays at once when the app is back, even if the device could not be opened before.
void a_rest() {
    for (const std::optional<std::int64_t> ring :
         {std::optional<std::int64_t>(), std::optional<std::int64_t>(0)}) {
        MadeUpOutput output(ring);

        output.pass(5 * kSecond);
        output.core->rest(true);
        output.pass(kSecond);
        const std::int64_t mixed = output.mixed;
        const std::size_t got = output.device->got.size();

        CHECK(output.core->rests() && !output.core->playing() && !output.timeline.running());
        output.pass(600 * kSecond);
        CHECK(output.mixed == mixed && output.device->got.size() == got);
        CHECK(output.device->opened == 1);

        output.core->rest(false);
        output.pass(kSecond);
        CHECK(output.device->opened == 2 && output.core->playing());
        CHECK(output.mixed - mixed < 52'000 && output.mixed - mixed > 40'000);
        const std::size_t back = output.device->got.size();

        output.pass(10 * kSecond);
        const Heard heard = look(output.device->got, back);

        CHECK(heard.silent == 0 && heard.skipped == 0 && heard.again == 0);
        CHECK(output.device->opened == 2 && output.core->underruns() == 0);

        // No device for minutes, so that the next try is far off.
        output.device->broken = true;
        output.device->is_lost = true;
        output.pass(120 * kSecond);
        output.core->rest(true);
        output.pass(kSecond);
        output.device->broken = false;
        output.core->rest(false);
        output.pass(kSecond / 2);
        CHECK(output.core->playing());
    }
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    a_good_device();
    a_late_device();
    a_silent_device();
    a_lost_device();
    a_device_with_its_own_clock();
    a_chosen_device();
    no_ring();
    a_sleep();
    a_rest();

    return test::result();
}
