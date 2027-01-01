// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A made-up playback device behind the output's own interface (taunter/output/device.h), which does what a
// test tells it: asks late, not at all, too fast, too slowly, vanishes, cannot be opened, or says something
// wrong about its position. And the made-up time in which it, the mixer and the worker take their turns:
// nothing waits, no thread runs, and every run is the same.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "taunter/control/timeline.h"
#include "taunter/output/device.h"
#include "taunter/output/output_core.h"
#include "tests/taunter/fake_device.h"
#include "tests/taunter/realtime_guard.h"

namespace openrac::test {

// The device. One thread's, as all of it.
class MadeUpDevice final : public taunter::Device {
public:
    Result<taunter::DeviceInfo> open(
        const taunter::DeviceRequest& request, taunter::FrameSource& source
    ) override {
        ++opened;

        // Neither that one nor any.
        if (broken || (!request.name.empty() && !names_now.contains(request.name))) {
            return unexpected(Error{"it cannot be opened"});
        }

        m_source = &source;
        channels = request.channels <= speakers ? request.channels : 2;
        m_openings.push_back({static_cast<std::int64_t>(got.size()), g_time_ns, extra});
        m_since = g_time_ns;
        m_asked = 0;
        m_handed = 0;
        is_lost = false;
        name = request.name.empty() ? "the default" : request.name;

        // What it holds itself is asked for at once.
        for (std::int64_t n = 0; n < own_periods; ++n) {
            ask();
        }

        return taunter::DeviceInfo{name, period, own_periods * period, 48'000, channels};
    }

    void close() override { m_source = nullptr; }

    [[nodiscard]] bool lost() const noexcept override { return is_lost; }

    [[nodiscard]] taunter::DevicePosition position() const noexcept override { return m_position; }

    [[nodiscard]] std::vector<std::string> names() override {
        return {names_now.begin(), names_now.end()};
    }

    // Returns when it asks next; far off while it does not.
    [[nodiscard]] std::int64_t next_ask() const {
        // Closed, or silent.
        if (m_source == nullptr || silent) {
            return kNever;
        }

        const double frames = static_cast<double>((m_asked + 1) * period);

        return m_since + static_cast<std::int64_t>(frames * 1e9 / (48'000.0 * speed))
               + (late ? late(m_asked) : 0);
    }

    // Asks for the next frames, now.
    void ask_next() {
        ++m_asked;
        ask();
    }

    // Its share of a computer's sleep.
    void sleep(std::int64_t ns) { m_since += ns; }

    // Returns the frame that leaves the speaker now, as it is.
    [[nodiscard]] double truth() const {
        const double seconds = static_cast<double>(g_time_ns - m_since) / 1e9;

        return seconds * 48'000.0 * speed - static_cast<double>(extra);
    }

    // Returns when the frame `n` of what it was given left the speaker, in ns.
    [[nodiscard]] double heard_ns(std::int64_t n) const {
        Opening opening;

        // The last time it was opened before.
        for (const Opening& each : m_openings) {
            opening = each.first <= n ? each : opening;
        }

        return static_cast<double>(opening.time_ns)
               + static_cast<double>(n - opening.first + opening.extra) * 1e9 / (48'000.0 * speed);
    }

    // Never, in made-up time.
    static constexpr std::int64_t kNever = std::int64_t{1} << 62;

    // What a test sets.
    std::size_t speakers = 2;                        // How many it has.
    std::int64_t period = 480;                       // The frames of a request.
    std::int64_t own_periods = 2;                    // Those it holds in its own buffers.
    std::int64_t extra = 960;                        // How long a frame takes after them.
    double speed = 1.0;                              // Its clock against time.
    bool silent = false;                             // It asks for nothing any more.
    bool broken = false;                             // It cannot be opened.
    bool is_lost = false;                            // It says it is gone.
    std::function<std::int64_t(std::int64_t)> late;  // How late its request number so is, in ns.
    // What it says of its position, in place of the truth.
    std::function<taunter::DevicePosition(taunter::DevicePosition)> say;
    std::set<std::string> names_now;  // The devices there are, but for the default.

    // What came of it.
    std::vector<float> got;    // Everything it was given, the left side.
    std::vector<float> wide;   // The same, every side.
    std::size_t channels = 2;  // The samples of a frame it asks for now.
    int opened = 0;            // How often it was to be opened.
    std::string name;          // Which one plays.

private:
    // One time it was opened.
    struct Opening {
        std::int64_t first = 0;    // The first frame it was given then.
        std::int64_t time_ns = 0;  // When.
        std::int64_t extra = 0;    // Its extra then.
    };

    // Takes a request's frames.
    void ask() {
        std::vector<float> out(static_cast<std::size_t>(period) * channels);

        {
            // It may do on this thread what a mixer may, and no more.
            const RealtimeGuard guard;

            m_source->take(out, channels);
        }
        m_handed += period;

        // Side by side they are the same.
        for (std::size_t n = 0; n < out.size(); n += channels) {
            got.push_back(out[n]);
        }

        wide.insert(wide.end(), out.begin(), out.end());

        m_position = {
            static_cast<std::int64_t>(std::max(truth(), 0.0)), g_time_ns, taunter::Trust::Reported
        };

        if (say) {
            m_position = say(m_position);
        }
    }

    std::vector<Opening> m_openings;           // Every time.
    taunter::FrameSource* m_source = nullptr;  // Null while closed.
    std::int64_t m_since = 0;                  // When it was opened.
    std::int64_t m_asked = 0;                  // The requests since then, but for the first ones.
    std::int64_t m_handed = 0;                 // The frames it was given.
    taunter::DevicePosition m_position;        // What it says.
};

// What an output plays, when it is not each frame's own number.
struct PlaysEngine {
    std::function<void(std::span<float>)> render;  // The engine's next frames.
    taunter::Timeline* timeline = nullptr;         // And its line.
};

// The output on such a device, in made-up time. What is mixed is each frame's own number, from 1, or an
// engine's.
class MadeUpOutput {
public:
    // One whose ring has `ring` frames, or as many as it takes, on the device called `name`.
    explicit MadeUpOutput(
        std::optional<std::int64_t> ring = std::nullopt,
        const std::function<void(MadeUpDevice&)>& set_up = {},
        std::string name = {},
        const PlaysEngine& engine = {}
    ) {
        auto made = std::make_unique<MadeUpDevice>();

        device = made.get();

        if (set_up) {
            set_up(*device);
        }

        taunter::OutputParts parts;

        parts.device = std::move(made);
        parts.render = [this](std::span<float> out) {
            render(out);
        };
        parts.timeline = &timeline;

        if (engine.render) {
            parts.render = engine.render;
            parts.timeline = engine.timeline;
        }

        parts.ring = ring;
        parts.device_name = std::move(name);
        core = std::make_unique<taunter::OutputCore>(std::move(parts));
        m_next_mix = g_time_ns;
        m_next_tend = g_time_ns;
    }

    // Lets `ns` pass. `each`, when there is one, is called after everything that happens.
    void pass(std::int64_t ns, const std::function<void()>& each = {}) {
        const std::int64_t until = g_time_ns + ns;

        // Whatever is next.
        while (true) {
            const std::int64_t next = std::min({m_next_mix, m_next_tend, device->next_ask()});

            if (next > until) {
                break;
            }

            g_time_ns = std::max(g_time_ns, next);

            // The device first: its thread is the most pressing.
            if (device->next_ask() <= g_time_ns) {
                device->ask_next();
            } else if (m_next_mix <= g_time_ns) {
                m_next_mix = std::max(mix(), g_time_ns + 1) + (mixer_late ? mixer_late() : 0);
            } else {
                core->tend(g_time_ns);
                m_next_tend = g_time_ns + 100 * kMs;
            }

            if (each) {
                each();
            }
        }

        g_time_ns = until;
    }

    // The computer sleeps: the time of day goes on, and nothing else does.
    void sleep(std::int64_t ns) {
        g_time_ns += ns;
        device->sleep(ns);
        m_next_mix += ns;
        m_next_tend += ns;
    }

    MadeUpDevice* device = nullptr;             // The output's.
    taunter::Timeline timeline{&made_up_time};  // As an engine's.
    std::unique_ptr<taunter::OutputCore> core;  // The output.
    std::int64_t mixed = 0;                     // The frames mixed.
    std::function<std::int64_t()> mixer_late;   // How late the mixer's next turn is, in ns.

private:
    // The mixer's turn, watched. Returns when it has the next.
    std::int64_t mix() {
        const RealtimeGuard guard;

        return core->mix(g_time_ns);
    }

    // Each frame's number on both sides.
    void render(std::span<float> out) {
        for (std::size_t n = 0; n < out.size(); n += 2) {
            ++mixed;
            out[n] = static_cast<float>(mixed);
            out[n + 1] = static_cast<float>(mixed);
        }
    }

    std::int64_t m_next_mix = 0;   // When the mixer has its turn.
    std::int64_t m_next_tend = 0;  // When the worker has.
};

}  // namespace openrac::test
