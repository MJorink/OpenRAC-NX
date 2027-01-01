// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The engine of a program nobody hears (taunter/control/silent_engine.h): it tells the game of its banks what the
// engine that plays tells it, and of everything asked for that it did not start.

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include "openrac/sound_engine.h"
#include "taunter/api/engine.h"
#include "taunter/control/playing_engine.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::BankSound;

namespace {

// Returns the engine of a program nobody hears.
std::unique_ptr<Engine> silent_engine() {
    Host host = test::disc_host();

    host.silent = true;

    return make_engine(host);
}

// Checks that the frame limiter can absorb a tick's work in a silent copy too.
void test_silent_tick_budget() {
    const std::unique_ptr<Engine> silent = silent_engine();
    const auto plays = std::make_unique<PlayingEngine>(test::disc_host());

    CHECK(silent->stall_ns() > 0);
    CHECK(silent->stall_ns() == plays->stall_ns());
}

// Checks that it loads and refuses the same banks as the engine that plays, under the same numbers, from memory and
// from the disc.
void the_same_banks(std::span<const std::uint8_t> bank) {
    const std::unique_ptr<Engine> silent = silent_engine();
    const auto plays = std::make_unique<PlayingEngine>(test::disc_host());
    std::mt19937 random(3);

    // Whole ones, cut ones and damaged ones.
    for (int n = 0; n < 200; ++n) {
        std::vector<std::uint8_t> file(bank.begin(), bank.end());

        if (n % 3 == 1) {
            file.resize(random() % file.size());
        } else if (n % 3 == 2) {
            file[random() % 64] ^= static_cast<std::uint8_t>(1 + random() % 255);
        }

        CHECK(silent->sounds().load_bank(file) == plays->sounds().load_bank(file));
    }

    CHECK(silent->sounds().load_bank(bank) == plays->sounds().load_bank(bank));

    // On the disc behind some empty sectors, and where there is none.
    const std::size_t sector = (test::disc_bytes.size() + 2047) / 2048;

    test::disc_bytes.resize(sector * 2048 + 16);
    test::disc_bytes.insert(test::disc_bytes.end(), bank.begin(), bank.end());

    for (const std::uint32_t offset : {16u, 0u, 1'000'000u}) {
        const auto at = static_cast<std::uint32_t>(sector);
        const std::uint32_t handle = silent->sounds().load_bank_from_disc(at, offset);

        CHECK(handle == plays->sounds().load_bank_from_disc(at, offset));
        CHECK((handle != 0) == (offset == 16));
    }
}

// Checks the answers about what it does not play, and that it has nothing for an output.
void nothing_plays(std::span<const std::uint8_t> bank, std::uint32_t recording) {
    const std::unique_ptr<Engine> engine = silent_engine();
    const std::uint32_t handle = engine->sounds().load_bank(bank);
    std::array<float, 960> mix{};
    std::array<StreamState, 4> states{};

    mix.fill(0.5f);
    CHECK(engine->sounds().play(handle, 0, {.volume = 0x400}) == 0);
    CHECK(!engine->sounds().playing(0) && engine->sounds().set_params(0, 1, {}) == 0);
    CHECK(engine->streams().play({.sector = recording, .volume = 0x400, .group = 1}) == 0);
    CHECK(!engine->streams().live(0) && !engine->streams().buffered(0));
    CHECK(engine->streams().remaining_ms(0) == 0 && engine->streams().states(states) == 0);
    CHECK(engine->mods().play(0, 1.0f, 1.0f, false) == 0);
    engine->sounds().set_ducker(0, {.source = 6, .targets = 0x3B, .level = 0x6666});
    engine->render(mix);
    CHECK(std::ranges::all_of(mix, [](float sample) { return sample == 0.0f; }));

    // No clock for an output, no movie, no chat.
    CHECK(engine->timeline() == nullptr && engine->heard_link() == nullptr);
    CHECK(engine->movie() == nullptr && engine->chat() == nullptr);
}

// Checks that a save state of it keeps the volumes and the next bank's number, and that a damaged one is refused.
void its_save_state(std::span<const std::uint8_t> bank) {
    const std::unique_ptr<Engine> engine = silent_engine();
    std::vector<std::uint8_t> state(kSnapshotBytes);
    std::vector<std::uint8_t> again(kSnapshotBytes);

    engine->sounds().set_group_volume(2, 0x123);
    CHECK(engine->sounds().load_bank(bank) == 1 && engine->save_snapshot(state));
    CHECK(engine->sounds().load_bank(bank) == 2);
    CHECK(engine->load_snapshot(state) && engine->save_snapshot(again) && again == state);
    CHECK(engine->sounds().load_bank(bank) == 2);
    CHECK(!engine->load_snapshot(std::span(state).first(100)));
}

// Checks the games' own door: a program that says nobody hears it gets this engine.
void through_the_door(std::span<const std::uint8_t> bank) {
    openrac_sound_silent();
    const std::uint32_t handle = openrac_sound_load_bank(bank.data(), bank.size());

    CHECK(handle != 0 && openrac_sound_play(handle, 0, 0x400, 0, 0, 0) == 0);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    constexpr std::array<BankSound, 2> kSounds{};
    const std::vector<std::uint8_t> bank = test::sounds::make_bank(kSounds);

    const std::uint32_t recording = test::put_vag(
        assets::encode_adpcm(test::sounds::sine(450.0, 44'100, 4'410, 0.4), false), 44'100
    );

    test_silent_tick_budget();
    the_same_banks(bank);
    nothing_plays(bank, recording);
    its_save_state(bank);
    through_the_door(bank);

    return test::result();
}
