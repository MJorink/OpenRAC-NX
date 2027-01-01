// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How long a sound takes from the game's call to Windows' mixer, with the engine and its output on the real default
// device:
//
//   openrac_taunter_call_to_sound [TICKS A SECOND] [SOUNDS] [OPENRAC_AUDIO_BUFFER_MS]
//
// It plays tones far too quiet to hear, records what the device is given (WASAPI's loopback) and finds each in it. What
// the device adds after that is not in it. Anything else that plays on the computer meanwhile disturbs it. Windows alone
// has such a recording; it is no test of the suite.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <miniaudio.h>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <SDL3/SDL_init.h>

#include "common/precise_wait.h"
#include "taunter/control/playing_engine.h"
#include "taunter/mix/limiter.h"
#include "taunter/output/output.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac;
using Clock = std::chrono::steady_clock;

namespace {

// Beside the sample's level: -66 dB.
constexpr float kQuiet = 0.0005f;

// What the device was given, and when its first frame came as nearly as the system says.
struct Recording {
    std::vector<float> left;                        // Room for all of it, made before.
    std::atomic<std::size_t> frames{0};             // How much there is.
    std::atomic<std::int64_t> first_ns{INT64_MAX};  // When the first one was, at the latest.
};

// Returns the time.
std::int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch())
        .count();
}

// Takes what was recorded. The system's thread.
void recorded(ma_device* device, void*, const void* input, ma_uint32 frames) {
    auto& to = *static_cast<Recording*>(device->pUserData);
    const auto* const samples = static_cast<const float*>(input);
    const std::size_t at = to.frames.load();

    for (std::size_t n = 0; n < frames && at + n < to.left.size(); ++n) {
        to.left[at + n] = samples[n * 2];
    }

    to.frames = at + frames;
    // A block may come late, never early.
    to.first_ns = std::min(
        to.first_ns.load(),
        now_ns() - static_cast<std::int64_t>(static_cast<double>(at + frames) * 1e9 / 48'000.0)
    );
}

// The program around the engine: no disc and no mods.
taunter::Host no_host() {
    return {
        .disc_available = [] { return false; },
        .read_disc = [](std::uint64_t, void*, std::size_t) { return false; },
        .read_disc_some = [](std::uint64_t, void*, std::size_t) { return std::size_t{0}; },
        .mods_dir = []() -> const char* { return nullptr; },
        .mods_generation = [] { return 0u; },
    };
}

// An engine and what it plays through, as program/sound.cpp puts them together.
struct Playing {
    std::unique_ptr<taunter::Engine> engine;
    std::unique_ptr<taunter::Output> output;
    taunter::Limiter limiter{taunter::kLookAhead};
    std::vector<float> mix;
};

// Opens `playing` as program/sound.cpp does, `ahead_ms` ahead when that is not 0.
void open(Playing& playing, int ahead_ms) {
    taunter::OutputParts parts;

    playing.engine = std::make_unique<taunter::PlayingEngine>(no_host());
    parts.device = taunter::make_miniaudio_device();
    parts.render = [&playing](std::span<float> out) {
        playing.engine->render(out);
        playing.limiter.process(out);

        for (float& sample : out) {
            sample *= kQuiet;
        }
    };
    parts.timeline = playing.engine->timeline();

    // As much as asked for, less what a command and the limiter take.
    if (ahead_ms != 0) {
        parts.ring = ahead_ms * 48 - 288;
    }

    playing.output = std::make_unique<taunter::Output>(std::move(parts));
    playing.engine->set_unheard(
        [](void* output) { return static_cast<taunter::Output*>(output)->core().unheard_frames(); },
        playing.output.get()
    );
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a tool; an exception ends it with a failure
int main(int argc, char** argv) {
    const double rate = argc > 1 ? std::atof(argv[1]) : 60.0;
    const int sounds = argc > 2 ? std::atoi(argv[2]) : 100;
    const int ahead = argc > 3 ? std::atoi(argv[3]) : 0;
    const auto playing = std::make_unique<Playing>();
    const auto tape = std::make_unique<Recording>();
    ma_device_config config = ma_device_config_init(ma_device_type_loopback);
    ma_device loopback;

    tape->left.resize(static_cast<std::size_t>(sounds + 20) * 48'000);
    config.capture.format = ma_format_f32;
    config.capture.channels = 2;
    config.sampleRate = 48'000;
    config.dataCallback = &recorded;
    config.pUserData = tape.get();
    open(*playing, ahead);

    if (ma_device_init(nullptr, &config, &loopback) != MA_SUCCESS
        || ma_device_start(&loopback) != MA_SUCCESS) {
        std::printf("there is no device, or no loopback of it\n");
        return 1;
    }

    const test::sounds::BankSound tone{.lasts = test::sounds::Lasts::Once};
    const std::uint32_t bank =
        playing->engine->sounds().load_bank(test::sounds::make_bank(std::span(&tone, 1)));
    std::vector<std::int64_t> calls;
    Clock::time_point due = Clock::now() + std::chrono::seconds(1);

    // A game of so many ticks, a sound every 20 to 30 of them.
    for (int tick = 0; static_cast<int>(calls.size()) < sounds; ++tick) {
        precise_wait::until(due);

        if (tick % (20 + static_cast<int>(calls.size()) % 11) == 0) {
            calls.push_back(now_ns());
            playing->engine->sounds().play(bank, 0, {.volume = 0x400});
            tick = 0;
        }

        playing->engine->ticked();
        due +=
            std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / rate));
    }

    precise_wait::until(due + std::chrono::milliseconds(500));
    ma_device_uninit(&loopback);
    std::vector<double> delays;

    // Where each begins: the first sample well above what is there without one.
    for (const std::int64_t call : calls) {
        const auto from =
            static_cast<std::size_t>(static_cast<double>(call - tape->first_ns) * 48'000.0 / 1e9);

        for (std::size_t n = from; n < from + 9'600 && n < tape->left.size(); ++n) {
            if (std::abs(tape->left[n]) > kQuiet * 0.05f) {
                delays.push_back(static_cast<double>(n - from) / 48.0);
                break;
            }
        }
    }

    if (delays.empty()) {
        std::printf("nothing was heard\n");
        return 1;
    }

    std::ranges::sort(delays);
    std::printf(
        "%.2f ticks: %zu of %d sounds; %.1f to %.1f ms, on average %.1f, half within %.1f to "
        "%.1f\n",
        rate,
        delays.size(),
        sounds,
        delays.front(),
        delays.back(),
        std::accumulate(delays.begin(), delays.end(), 0.0) / static_cast<double>(delays.size()),
        delays[delays.size() / 4],
        delays[delays.size() * 3 / 4]
    );
    playing->engine->set_unheard(nullptr, nullptr);

    return 0;
}
