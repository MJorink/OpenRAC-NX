// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's thread and Taunter's engine (taunter/control/playing_engine.h): none of its calls about sounds
// and recordings takes a lock or waits, whatever the mixer and the worker that reads the recordings are
// doing, and one from another thread does nothing.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "common/joining_thread.h"
#include "common/log.h"
#include "taunter/control/playing_engine.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"

using namespace openrac;
using namespace openrac::taunter;
using test::Fault;
using test::RealtimeGuard;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

// Returns a bank of a short and a long sound, with the reverb.
std::vector<std::uint8_t> bank_file() {
    constexpr std::array<BankSound, 2> kSounds{
        BankSound{.lasts = Lasts::Once, .reverb = true}, BankSound{.group = 1}
    };

    return test::sounds::make_bank(kSounds);
}

// Returns the first thing `act` does that waits; it may use the heap, as the game itself does.
Fault waits(const std::function<void()>& act) {
    const RealtimeGuard guard(Fault::Heap);

    act();

    return RealtimeGuard::take_fault();
}

// Returns how much of the first stream there is was heard.
std::uint64_t heard_frames(Streams& streams) {
    std::array<StreamState, 8> states;

    return streams.states(states) > 0 ? states[0].heard : 0;
}

// Checks each call about a bank sound, many times, against a mixer that never rests.
void bank_sounds_never_wait(Engine& engine) {
    Sounds& sounds = engine.sounds();
    const std::vector<std::uint8_t> file = bank_file();
    std::atomic<bool> leave{false};
    int waited = 0;
    int refused = 0;

    {
        const JoiningThread mixer([&] {
            std::vector<float> out(480);

            // As fast as it goes.
            while (!leave) {
                engine.render(out);
            }
        });

        // A bank's life.
        for (int n = 0; n < 200; ++n) {
            const std::uint32_t bank = sounds.load_bank(file);

            // Loading is left out: it logs, and reads the disc.
            const Fault fault = waits([&] {
                // Half a second of a busy level.
                for (std::int32_t i = 0; i < 30; ++i) {
                    const std::uint32_t sound = sounds.play(bank, i % 2, {0x400, -1, 0, 0});

                    refused += sound == 0 ? 1 : 0;
                    sounds.set_params(sound, 0x1F, {0x200, 90, 10, 10});
                    sounds.set_reverb(i % 10, 0x4000, i, i);
                    sounds.glide_reverb(0x2000, 10);
                    (void)sounds.playing(sound);
                    sounds.stop(sound);
                    engine.ticked();
                }

                sounds.stop_all();
                sounds.unload_bank(bank);
            });

            waited += fault != Fault::None ? 1 : 0;
        }

        leave = true;
    }

    CHECK(waited == 0);
    CHECK(refused == 0);
}

// Checks each call about recordings, and those about the groups they are in, the same way. A play is
// among them: it reads the recording's header, which this disc has in memory.
void recordings_never_wait(Engine& engine, std::uint32_t sector) {
    Streams& streams = engine.streams();
    Sounds& sounds = engine.sounds();
    std::atomic<bool> leave{false};
    int waited = 0;
    int refused = 0;

    {
        const JoiningThread mixer([&] {
            std::vector<float> out(480);

            // As fast as it goes.
            while (!leave) {
                engine.render(out);
            }
        });

        // A scene's recordings, a second one put after the first.
        for (int n = 0; n < 300; ++n) {
            const Fault fault = waits([&] {
                const std::uint32_t first = streams.play(
                    {.sector = sector, .left_sector = sector, .volume = 0x400, .group = n % 4}
                );
                const std::uint32_t next = streams.play(
                    {.sector = sector, .volume = 0x400, .queue_on = first, .loop = true}
                );
                std::array<StreamState, 8> states;

                refused += first == 0 || next == 0 ? 1 : 0;

                // Half a second.
                for (int tick = 0; tick < 30; ++tick) {
                    sounds.set_group_volume(tick % 4, 0x400 - tick);
                    sounds.pause_groups(1u << tick % 4);
                    sounds.continue_groups(0xF);
                    streams.set_group_gain(tick % 4, 0.5f);
                    streams.pause(first, tick % 2 == 0);
                    streams.set_volume(next, tick * 10);
                    streams.hold_music(tick % 3 == 0);
                    (void)streams.live(first);
                    (void)streams.buffered(next);
                    (void)streams.remaining_ms(next);
                    (void)streams.states(states);
                    (void)sounds.playing(first);
                    (void)sounds.set_params(next, 1, {.volume = 0x100});
                    engine.ticked();
                }

                streams.hold_music(false);
                streams.stop(n % 2 == 0 ? next : 0);
            });

            waited += fault != Fault::None ? 1 : 0;
        }

        leave = true;
    }

    CHECK(waited == 0);
    CHECK(refused == 0);
}

// Returns whether the file at `path` has a line with `words`.
bool has_line(const std::filesystem::path& path, std::string_view words) {
    std::ifstream file(path);
    std::string line;

    // To its end.
    while (std::getline(file, line)) {
        if (line.find(words) != std::string::npos) {
            return true;
        }
    }

    return false;
}

// Checks that the game does not wait for the log either when a recording was read too late, as a slow disc or
// a busy computer has it, and that the log has it all the same. The disc is held back, so it happens every
// time.
void a_late_read_is_no_wait(Engine& engine, std::uint32_t sector) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "openrac_taunter_game_thread.log";
    constexpr std::string_view kLine = "was not read in time";
    Streams& streams = engine.streams();
    std::vector<float> out(480);
    const std::uint32_t stream =
        streams.play({.sector = sector, .volume = 0x400, .group = 2, .loop = true});

    std::filesystem::remove(path);
    log::set_file(path.string().c_str());

    // Its first piece.
    while (!streams.buffered(stream)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    test::disc_waits = true;

    std::uint64_t before = 0;

    // Until it stands, since what was read is over. The game's ticks go on: without them all of it would stand.
    for (int still = 0; still < 100;) {
        engine.ticked();
        engine.render(out);
        const std::uint64_t heard = heard_frames(streams);

        still = heard == before && heard > 0 ? still + 1 : 0;
        before = heard;
    }

    test::disc_waits = false;
    Fault fault = Fault::None;

    // Until it goes on, and a while longer: the mixer says it then.
    for (int n = 0, moving = 0; n < 5'000 && moving < 20; ++n) {
        engine.render(out);
        const Fault now = waits([&] {
            engine.ticked();
            (void)streams.live(stream);
        });

        fault = fault == Fault::None ? now : fault;
        moving += heard_frames(streams) > before ? 1 : 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK(fault == Fault::None);

    // Another thread writes it soon.
    for (int n = 0; n < 5'000 && !has_line(path, kLine); ++n) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK(has_line(path, kLine));
    log::set_file(nullptr);
    std::filesystem::remove(path);
    streams.stop(0);
}

// Checks that a call from another thread changes nothing and answers as for nothing, and that the game's
// own go on.
void another_threads_call_does_nothing(Engine& engine) {
    Sounds& sounds = engine.sounds();
    const std::uint32_t bank = sounds.load_bank(bank_file());
    const std::uint32_t sound = sounds.play(bank, 1, {0x400, -1, 0, 0});

    CHECK(bank != 0 && sound != 0);
    {
        const JoiningThread other([&] {
            CHECK(sounds.load_bank(bank_file()) == 0);
            CHECK(sounds.play(bank, 1, {0x400, -1, 0, 0}) == 0);
            CHECK(!sounds.playing(sound));
            sounds.stop_all();
            sounds.unload_bank(bank);
            engine.ticked();
            // This one may come from any.
            engine.hold(false);
        });
    }
    CHECK(sounds.playing(sound));
    CHECK(sounds.play(bank, 1, {0x400, -1, 0, 0}) == sound + 1);
    sounds.unload_bank(bank);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    std::mt19937 random{1};
    // Ten seconds, which nobody waits for.
    const std::uint32_t sector = test::put_vag(test::noise_blocks(15'750, random), 44'100);
    const auto engine = std::make_unique<PlayingEngine>(test::disc_host());

    bank_sounds_never_wait(*engine);
    recordings_never_wait(*engine, sector);
    a_late_read_is_no_wait(*engine, sector);
    another_threads_call_does_nothing(*engine);

    return test::result();
}
