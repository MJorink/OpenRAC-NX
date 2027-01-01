// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Runs that repeat (OPENRAC_AUDIO_TICKED): no device and no mixer thread, each tick mixes its own
// frames on the game's thread, and a command acts at the first of them. The same made-up game must
// give the same samples and answers bit for bit however long its ticks take, and those it always
// gave (record.h). Bank sounds only: the recordings are in streams.cpp.

#include <algorithm>
#include <cfenv>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include "taunter/api/engine.h"
#include "taunter/control/registry.h"
#include "taunter/control/snapshot.h"
#include "taunter/mix/float_mode.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/record.h"
#include "tests/taunter/stand_in_mixer.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

// How often the time of day was asked for: a run that repeats may not know it.
int g_asked = 0;

// Returns a time of day, another one each time.
std::int64_t counted_time() noexcept {
    return ++g_asked * std::int64_t{1'234'567'890};
}

// The core, on one bus.
class Run {
public:
    // Loads the bank `file`.
    std::uint32_t load(std::span<const std::uint8_t> file) {
        return m_registry.add_bank(test::make_playable_bank(file));
    }

    // Returns the calls for its sounds.
    [[nodiscard]] Registry& sounds() { return m_registry; }

    // The end of a tick, as the plan's chapter 7 has it: the lane, the mix, the events.
    void tick(std::span<float> out) {
        m_registry.tick();
        m_mixer.render(out, m_held);
        m_registry.tick();
    }

    // Holds the sound.
    void hold(bool held) { m_held = held; }

private:
    CommandLanes m_lanes{&counted_time};            // To the mixer; its timeline follows no clock.
    EventQueue m_events;                            // And back.
    test::StandInMixer m_mixer{m_lanes, m_events};  // On the game's thread.
    Registry m_registry{m_lanes, m_events};         // Its answers.
    bool m_held = false;                            // hold()'s.
};

// ---- The game ----

// What a run gave.
struct Outcome {
    std::vector<float> mix;           // Every sample.
    std::vector<std::uint32_t> said;  // Every answer.

    bool operator==(const Outcome&) const = default;
};

// Returns a bank with every way to end, and instance limits.
std::vector<std::uint8_t> bank_file() {
    constexpr std::array<BankSound, 5> kSounds{
        BankSound{},
        BankSound{.lasts = Lasts::Once, .group = 1},
        BankSound{.lasts = Lasts::LongRelease, .group = 2, .reverb = true},
        BankSound{.lasts = Lasts::Once, .group = 3, .limit = 2, .flags = 0x18},
        BankSound{.lasts = Lasts::LongRelease, .limit = 1, .flags = 0x28},
    };

    return test::sounds::make_bank(kSounds);
}

// Asks `run` for one thing a game may ask, as `random` has it. Adds what it answers to `said`, and
// a sound it starts to `sounds`.
void ask(
    Run& run,
    std::uint32_t bank,
    std::mt19937& random,
    std::vector<std::uint32_t>& sounds,
    std::vector<std::uint32_t>& said
) {
    const std::uint32_t some = sounds[random() % sounds.size()];
    const auto number = static_cast<std::int32_t>(random() % 0x400);
    const std::uint32_t what = random() % 12;

    // Plays the most often.
    if (what < 4) {
        sounds.push_back(run.sounds().play(bank, number % 5, {0x100 + number / 2, -1, 0, 0}));
        said.push_back(sounds.back());
    } else if (what < 6) {
        run.sounds().stop(some);
    } else if (what == 6) {
        said.push_back(run.sounds().set_params(some, 0x10, {0, 0, 0, number * 16}));
    } else if (what == 7) {
        run.sounds().pause_groups(1u << (number % 4));
    } else if (what == 8) {
        run.sounds().continue_groups(0xF);
    } else if (what == 9) {
        run.sounds().set_group_volume(static_cast<std::uint32_t>(number % 4), 0x200 + number / 2);
    } else if (what == 10) {
        run.sounds().set_reverb(number % 10, 0x3000, 100, 40);
    } else {
        // The menu opens and shuts, and is mostly shut.
        run.hold(number < 0x80);
    }
}

// Plays a made-up game of half a minute at `rate` ticks a second on a core of its own. With `slow`, some
// ticks take a while longer.
Outcome play_game(std::uint32_t rate, bool slow) {
    const auto run = std::make_unique<Run>();
    std::mt19937 random(rate);
    const std::uint32_t bank = run->load(bank_file());
    std::vector<std::uint32_t> sounds(1, 0);
    std::vector<float> frame(std::size_t{48'000 / rate} * 2);
    Outcome result;

    // Tick after tick: some calls, then its frames.
    for (std::uint32_t n = 0; n < 30 * rate; ++n) {
        // None to three.
        for (std::uint32_t calls = random() % 4; calls > 0; --calls) {
            ask(*run, bank, random, sounds, result.said);
        }

        result.said.push_back(run->sounds().playing(sounds.back()) ? 1 : 0);

        // A tick that takes longer.
        if (slow && n % 97 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        run->tick(frame);
        result.mix.insert(result.mix.end(), frame.begin(), frame.end());
        result.said.push_back(run->sounds().playing(sounds.back()) ? 1 : 0);

        // The last ones are asked about.
        if (sounds.size() > 20) {
            sounds.erase(sounds.begin());
        }
    }

    return result;
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a
// failure
int main() {
    int runs = 0;                  // The games played.
    std::optional<Outcome> usual;  // The first one.

    // The two tick rates, first as a computer counts and then as the game's thread does, on which a
    // repeatable run mixes (runtime/ee.cpp): it rounds towards 0, and takes tiny numbers as 0. The
    // golden files are made so.
    for (const std::uint32_t rate : {60u, 50u, 60u, 50u}) {
        const bool as_the_game = runs++ >= 2;
        std::optional<AudioFloatMode> tiny;

        if (as_the_game) {
            tiny.emplace();
            std::fesetround(FE_TOWARDZERO);
        }

        const Outcome first = play_game(rate, false);
        const Outcome second = play_game(rate, true);
        const auto heard =
            std::ranges::count_if(first.mix, [](float sample) { return sample != 0.0f; });

        CHECK(first == second);
        test::Record record;

        for (const std::uint32_t answer : first.said) {
            record.said(answer);
        }

        // Ten seconds each.
        for (std::size_t part = 0; part < 3; ++part) {
            record.heard(
                std::span(first.mix).subspan(first.mix.size() / 3 * part, first.mix.size() / 3)
            );
            record.part();
        }

        CHECK(
            rate == 60 ? record.is(0xCD86'C906'816E'7919, {0.142904, 0.122803, 0.117987})
                       : record.is(0xC1DE'6071'D027'6AAF, {0.090492, 0.121823, 0.094610})
        );
        CHECK(heard > 500'000);
        // Mixing leaves the game's rounding as it is.
        CHECK(std::fegetround() == (as_the_game ? FE_TOWARDZERO : FE_TONEAREST));
        CHECK(!as_the_game || rate != 60 || *usual != first);

        // The usual way's 60 ticks, to see that the modes differ at all.
        if (runs == 1) {
            usual = first;
        }
    }

    // Nor was the time of day asked for.
    CHECK(g_asked == 0);

    return test::result();
}
