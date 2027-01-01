// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Asks a real sound device how it serves Taunter's output, in silence:
//
//   openrac_taunter_device_probe [SECONDS]
//
// It prints what was opened, how regular the device's requests are, how far its word about its position is
// from the smooth clock made of it, how long a frame takes from the ring to the speaker, and what the ring
// came to. For whoever has a device to look at: it is no test of the suite.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include <thread>

#include "taunter/control/timeline.h"
#include "taunter/output/output.h"

using namespace openrac::taunter;

// NOLINTNEXTLINE(bugprone-exception-escape): a tool; an exception ends it with a failure
int main(int argc, char** argv) {
    const int seconds = argc > 1 ? std::atoi(argv[1]) : 5;
    const auto timeline = std::make_unique<Timeline>();
    OutputParts parts;

    parts.device = make_miniaudio_device();
    parts.render = [](std::span<float> out) {
        std::ranges::fill(out, 0.0f);
    };
    parts.timeline = timeline.get();

    const auto output = std::make_unique<Output>(std::move(parts));
    OutputCore& core = output->core();

    // A line a second.
    for (int n = 0; n < seconds; ++n) {
        double furthest = 0.0;

        // The clock against time, a look every 5 ms.
        const double from = core.heard().frame_at(timeline->time_ns());
        const std::int64_t from_ns = timeline->time_ns();

        while (timeline->time_ns() - from_ns < 1'000'000'000) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            const std::int64_t now = timeline->time_ns();
            const double steady = from + static_cast<double>(now - from_ns) * 48'000.0 / 1e9;

            furthest = std::max(furthest, std::abs(core.heard().frame_at(now) - steady) / 48.0);
        }

        const DeviceInfo device = core.device();
        const OutputHealth health = core.take_health();

        std::printf(
            "%s \"%s\" %u Hz, period %lld, buffers %lld | %u requests, longest gap %.1f ms, "
            "underruns %u (%u frames), %lld left in the ring at least, reopens %u, longest mix "
            "%.2f ms | ring %lld, trust %d, "
            "ring to speaker %.1f ms, clock within %.2f ms of even %s\n",
            core.playing() ? "plays on" : "no device,",
            device.name.c_str(),
            device.rate,
            static_cast<long long>(device.period),
            static_cast<long long>(device.buffered),
            health.requests,
            health.worst_gap_ms,
            health.underruns,
            health.short_frames,
            static_cast<long long>(health.least_left),
            health.reopens,
            health.worst_render_ms,
            static_cast<long long>(core.ring_frames()),
            static_cast<int>(core.heard().trust()),
            core.heard().device_seconds() * 1000.0,
            furthest,
            core.why_not().c_str()
        );
        std::fflush(stdout);
    }

    return core.playing() ? 0 : 1;
}
