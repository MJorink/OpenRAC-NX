// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The registry's answers (taunter/control/registry.h) in long made-up games: every answer and every save state is held
// to the last bit, and the mix by how loud it is (record.h). Then a mixer that stands still, one on its own thread,
// and the limits on what is lent.

#include "taunter/control/registry.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include "common/joining_thread.h"
#include "taunter/api/types.h"
#include "taunter/control/snapshot.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/record.h"
#include "tests/taunter/stand_in_mixer.h"

using namespace openrac::taunter;
using openrac::test::make_playable_bank;
using openrac::test::Record;
using openrac::test::StandInMixer;
using openrac::test::sounds::BankSound;
using openrac::test::sounds::Lasts;

namespace {

// Full volume, and the pan that asks for the sound's own place.
constexpr std::int32_t kFull = 0x400;
constexpr std::int32_t kOwnPan = -1;

// The frames the output has not played yet. One thread's.
std::size_t g_unheard = 0;

// Returns g_unheard, as an output that mixes ahead would its own count.
std::size_t unheard(void* /*user*/) {
    return g_unheard;
}

// A bank with every way to end and every rule for the instance limit.
std::vector<std::uint8_t> bank_file() {
    constexpr std::array<BankSound, 9> kSounds{
        BankSound{},
        BankSound{.lasts = Lasts::Once, .group = 1},
        BankSound{.lasts = Lasts::LongRelease, .group = 2, .reverb = true},
        BankSound{.lasts = Lasts::Once, .group = 3, .limit = 2, .flags = 8},
        BankSound{.lasts = Lasts::LongRelease, .group = 3, .limit = 2, .flags = 0x18},
        BankSound{.lasts = Lasts::LongRelease, .group = 1, .limit = 1, .flags = 0x28},
        BankSound{.lasts = Lasts::Once, .limit = 3, .flags = 0x38},
        BankSound{.limit = 1, .flags = 0x30},
        BankSound{.silent = true},
    };

    return openrac::test::sounds::make_bank(kSounds);
}

// The core: the registry, the lanes and the stand-in mixer.
struct NewCore {
    CommandLanes lanes;                 // From the registry to the mixer.
    EventQueue events;                  // And back.
    StandInMixer mixer{lanes, events};  // What plays.
    Registry registry{lanes, events};   // What answers.
};

// A made-up game that asks the core for what games do, and keeps every answer.
class MadeUpGame {
public:
    // A game of its own for each `seed`.
    explicit MadeUpGame(std::uint32_t seed) : m_random(seed) {}

    // Does one thing the game may do, and asks after the last sounds. All of it goes into `record`.
    void step(Record& record);

    // Returns how many sounds were started.
    [[nodiscard]] int started() const { return m_started; }

private:
    // Returns a number from 0 to below `end`.
    std::int32_t below(std::uint32_t end) { return static_cast<std::int32_t>(m_random() % end); }

    // Returns one of the last sounds, or now and then one that never was.
    std::uint32_t some_sound();
    // Returns one of the banks, or now and then one that is not loaded.
    std::uint32_t some_bank();
    // Returns made-up numbers for a play or a change, the library's words among them.
    SoundParams some_params();

    void load(Record& record);
    void play(Record& record);
    void change(Record& record);
    void groups();
    void mix(Record& record);
    void save(Record& record);

    std::mt19937 m_random;                // The same game every time.
    std::vector<std::uint32_t> m_banks;   // The banks loaded.
    std::vector<std::uint32_t> m_sounds;  // The last sounds started.
    std::vector<std::uint8_t> m_state;    // The last save state; empty before the first.
    int m_started = 0;                    // The sounds started.
    const std::vector<std::uint8_t> m_file = bank_file();                 // What is loaded.
    const std::unique_ptr<NewCore> m_core = std::make_unique<NewCore>();  // What is asked.
};

std::uint32_t MadeUpGame::some_sound() {
    return m_sounds.empty() || below(50) == 0
               ? 0xFFFF
               : m_sounds[static_cast<std::size_t>(
                     below(static_cast<std::uint32_t>(m_sounds.size()))
                 )];
}

std::uint32_t MadeUpGame::some_bank() {
    return m_banks.empty() || below(50) == 0 ? 0xFFFF
                                             : m_banks[static_cast<std::size_t>(
                                                   below(static_cast<std::uint32_t>(m_banks.size()))
                                               )];
}

SoundParams MadeUpGame::some_params() {
    // The words for keeping, a share of 127ths, and plain volumes.
    const std::array<std::int32_t, 6> volumes{0x7FFF'FFFF, -100, 0, kFull / 3, kFull / 2, kFull};
    // The words for the sound's own pan and for keeping it, and plain ones.
    const std::array<std::int32_t, 5> pans{kOwnPan, -2, 0, 90, 270};

    return {
        volumes[static_cast<std::size_t>(below(6))],
        pans[static_cast<std::size_t>(below(5))],
        below(2000) - 1000,
        below(0x10000) - 0x8000,
    };
}

void MadeUpGame::load(Record& record) {
    // At most four banks, so that they come and go.
    if (m_banks.size() < 4) {
        m_banks.push_back(m_core->registry.add_bank(make_playable_bank(m_file)));
        record.said(m_banks.back());
        return;
    }

    const std::uint32_t bank = some_bank();

    m_core->registry.unload_bank(bank);
    std::erase(m_banks, bank);
}

void MadeUpGame::play(Record& record) {
    const std::uint32_t bank = some_bank();
    const std::int32_t sound = below(11) - 1;  // One before the first to one past the last.
    const SoundParams params = some_params();
    const std::uint32_t handle = m_core->registry.play(bank, sound, params);

    record.said(handle);

    // Kept to be asked about: the last 40.
    if (handle != 0) {
        ++m_started;
        m_sounds.push_back(handle);
        m_sounds.erase(
            m_sounds.begin(), m_sounds.end() - std::min<std::ptrdiff_t>(40, std::ssize(m_sounds))
        );
    }
}

void MadeUpGame::change(Record& record) {
    const std::uint32_t sound = some_sound();

    // A stop as often as every third change.
    if (below(3) == 0) {
        m_core->registry.stop(sound);
        return;
    }

    const std::int32_t mask = below(0x20);
    const SoundParams params = some_params();

    record.said(m_core->registry.set_params(sound, mask, params));
}

void MadeUpGame::groups() {
    const auto mask = static_cast<std::uint32_t>(below(16));
    const auto group = static_cast<std::size_t>(below(4));
    const std::int32_t volume = below(kFull + 1);
    const std::int32_t type = below(12) - 1;    // One before the first type to one past the last.
    const std::int32_t delay = below(140) - 5;  // Past what there is at both ends.
    const std::int32_t feedback = below(140) - 5;  // The same.

    // One of the calls that are for no single sound.
    switch (below(6)) {
        case 0:
            m_core->registry.pause_groups(mask);
            break;
        case 1:
        case 2:
            m_core->registry.continue_groups(mask);
            break;
        case 3:
            m_core->registry.set_group_volume(group, volume);
            break;
        case 4:
            m_core->registry.set_reverb(type, volume * 30, delay, feedback);
            break;
        default:
            m_core->registry.glide_reverb(volume * 30, delay);
            break;
    }
}

void MadeUpGame::mix(Record& record) {
    // From less than a script's tick to a slow game's frame.
    const auto frames = static_cast<std::size_t>(below(1600)) + 1;
    std::vector<float> mixed(frames * 2);

    g_unheard = static_cast<std::size_t>(below(2000));
    m_core->mixer.render(mixed);
    record.heard(mixed);

    // Now and then the output stops mixing ahead, or starts to.
    if (below(100) == 0) {
        const UnheardFrames ahead = below(3) != 0 ? &unheard : nullptr;

        m_core->registry.set_unheard(ahead, nullptr);
    }
}

void MadeUpGame::save(Record& record) {
    // Saves twice as often as it loads.
    if (m_state.empty() || below(3) != 0) {
        m_state.assign(kSnapshotBytes, 0);
        CHECK(m_core->registry.save_snapshot(m_state));
        record.said(
            static_cast<std::int64_t>(std::accumulate(
                m_state.begin(),
                m_state.end(),
                std::uint64_t{0},
                [](std::uint64_t sum, std::uint8_t byte) { return sum * 31 + byte; }
            ))
        );
        return;
    }

    CHECK(m_core->registry.load_snapshot(m_state, make_playable_bank));
    m_banks.clear();
    const std::optional<Snapshot> loaded = read_snapshot(m_state);

    // The banks of the save state are those there are.
    for (const SnapshotBank& bank : loaded->banks) {
        m_banks.push_back(bank.handle);
    }
}

void MadeUpGame::step(Record& record) {
    const std::int32_t what = below(10'000);

    // A save state now and then: each is 8 MiB.
    if (what < 5) {
        save(record);
    } else if (what < 25) {
        m_core->registry.stop_all();
    } else if (what < 150) {
        load(record);
    } else if (what < 600) {
        groups();
    } else if (what < 3500) {
        play(record);
    } else if (what < 6500) {
        change(record);
    } else {
        mix(record);
    }

    // Every step, whether the last sounds play.
    for (const std::uint32_t sound : m_sounds) {
        record.said(m_core->registry.playing(sound) ? 1 : 0);
    }
}

// Checks long made-up games, each other than the last. The answers are those the engine before this one gave.
void every_answer_is_held() {
    Record record;

    // Eight games of 15,000 calls.
    for (std::uint32_t seed = 1; seed <= 8; ++seed) {
        MadeUpGame game(seed);

        for (int i = 0; i < 15'000; ++i) {
            game.step(record);
        }

        CHECK(game.started() > 1000);
        record.part();
    }

    CHECK(record.is(
        0x3BDE'D50A'0897'766C,
        {0.132307, 0.130497, 0.154796, 0.124365, 0.115106, 0.133701, 0.107553, 0.127183}
    ));
}

// Lets the mixer of `core` mix `frames` frames, a quantum at a time.
void mix(NewCore& core, std::size_t frames) {
    std::array<float, 480> quantum{};

    // 240 frames each.
    for (std::size_t done = 0; done < frames; done += quantum.size() / 2) {
        core.mixer.render(quantum);
    }
}

// The most commands that can wait (waiting_commands.h): three a sound, a pause between two plays, two
// a bank's place, one a group, and the last cut, the reverb and its glide.
constexpr std::size_t kMostWaiting = kMostSounds * 4 + 1 + kBankSlots * 2 + kVolumeGroups + 3;

// Checks a mixer that stands still while the game goes on for hours: what waits stays bounded, the
// game keeps its answers, and once the mixer runs every stop has its effect.
void a_mixer_that_stands_still() {
    const auto core = std::make_unique<NewCore>();
    Registry& registry = core->registry;
    const std::vector<std::uint8_t> file = bank_file();
    std::uint32_t bank = registry.add_bank(make_playable_bank(file));
    std::size_t most = 0;
    std::uint32_t last = 0;
    int refused = 0;

    // More than two hours of a call every tick.
    for (int i = 0; i < 500'000; ++i) {
        const std::uint32_t sound = registry.play(bank, i % 3, {kFull, kOwnPan, 0, 0});

        refused += sound == 0 ? 1 : 0;
        last = sound != 0 ? sound : last;
        registry.set_params(last, 1, {i % kFull, 0, 0, 0});
        registry.stop(last - static_cast<std::uint32_t>(i % 5));
        registry.set_group_volume(static_cast<std::size_t>(i % 16), kFull);

        // The game's menu now and then, a cut, and a level's end.
        if (i % 7 == 0) {
            registry.pause_groups(1u << (i % 4));
            registry.continue_groups(1u << (i % 4));
        }

        if (i % 5000 == 0) {
            registry.stop_all();
        }

        if (i % 50'000 == 0) {
            registry.unload_bank(bank);
            CHECK(!registry.playing(last));
            bank = registry.add_bank(make_playable_bank(file));
            CHECK(bank != 0);
        }

        registry.tick();
        most = std::max(most, registry.waiting());
    }

    CHECK(most <= kMostWaiting);
    // Far more than there can be were asked for, and the game was told so.
    CHECK(refused > 0);

    // The game stops every sound; the mixer comes back, and each one ends.
    const std::uint32_t kept = registry.play(bank, 0, {kFull, kOwnPan, 0, 0});

    // The last ones started, more than there can be.
    for (std::uint32_t sound = last; sound > last - 2 * kMostSounds; --sound) {
        registry.stop(sound);
    }

    CHECK(registry.playing(last));
    registry.stop(kept);
    mix(*core, 96'000);
    registry.tick();
    mix(*core, 96'000);
    registry.tick();
    CHECK(registry.waiting() == 0);

    // Not one of them plays on.
    for (std::uint32_t sound = last; sound > last - 2 * kMostSounds; --sound) {
        CHECK(!registry.playing(sound));
    }

    // It plays on.
    CHECK(registry.play(bank, 0, {kFull, kOwnPan, 0, 0}) != 0);
}

// Checks what the game is told when no more banks can be lent: handle 0, as for a damaged file, and
// plays from it that answer 0; and that there is room again once the mixer has given some back.
void more_banks_than_can_be_lent() {
    const auto core = std::make_unique<NewCore>();
    Registry& registry = core->registry;
    constexpr std::array<BankSound, 1> kSounds{};
    const std::vector<std::uint8_t> file = openrac::test::sounds::make_bank(kSounds);
    std::vector<std::uint32_t> banks;

    // As many as there are places.
    for (std::size_t i = 0; i < kBankSlots; ++i) {
        banks.push_back(registry.add_bank(make_playable_bank(file)));
        CHECK(banks.back() != 0);
    }

    CHECK(registry.add_bank(make_playable_bank(file)) == 0);
    CHECK(registry.play(0, 0, {kFull, kOwnPan, 0, 0}) == 0);
    // The ones before are as they were, and the next handle was not used up.
    CHECK(registry.play(banks.back(), 0, {kFull, kOwnPan, 0, 0}) != 0);
    registry.unload_bank(banks.back());
    CHECK(registry.add_bank(make_playable_bank(file)) == banks.back() + 1);

    // With a mixer that stands still, unloaded banks do not come back: the lane has their commands.
    std::uint32_t bank = banks.back() + 1;
    std::size_t loads = 0;

    // Ends when none can be lent, or after more than ever could be.
    while (bank != 0 && loads < 2 * kMostLent) {
        registry.unload_bank(bank);
        bank = registry.add_bank(make_playable_bank(file));
        ++loads;
    }

    CHECK(bank == 0);
    CHECK(loads > kMostLent / 2);
    // It mixes again, and gives them back.
    mix(*core, 480);
    registry.tick();
    CHECK(registry.add_bank(make_playable_bank(file)) != 0);
}

// Checks that an end from before a save state was loaded is not taken for a new sound's of the same
// handle.
void an_end_from_before_a_save_state() {
    const auto core = std::make_unique<NewCore>();
    Registry& registry = core->registry;
    const std::uint32_t bank = registry.add_bank(make_playable_bank(bank_file()));
    std::vector<std::uint8_t> state(kSnapshotBytes);

    CHECK(registry.save_snapshot(state));
    const std::uint32_t before = registry.play(bank, 0, {kFull, kOwnPan, 0, 0});

    CHECK(registry.load_snapshot(state, make_playable_bank));
    const std::uint32_t after = registry.play(bank, 0, {kFull, kOwnPan, 0, 0});

    // The mixer ends the old one before it hears of the save state, and the new one has started.
    core->events.send({.kind = EventKind::Ended, .handle = before, .frame = 0});
    CHECK(after == before);
    CHECK(registry.playing(after));
    mix(*core, 4800);
    CHECK(registry.playing(after));

    // A save state whose bank is none changes nothing.
    std::vector<std::uint8_t> broken = state;

    std::fill_n(
        broken.begin() + 100, 24, std::uint8_t{0}
    );  // The first bank's file, from its start.
    CHECK(!registry.load_snapshot(broken, make_playable_bank));
    CHECK(registry.playing(after));
}

// Checks the registry against a mixer on its own thread: every sound that is stopped ends, none
// plays again after it was over, and nothing is left behind.
void a_mixer_on_its_own_thread() {
    const auto core = std::make_unique<NewCore>();
    Registry& registry = core->registry;
    std::atomic<bool> leave{false};
    const std::uint32_t bank = registry.add_bank(make_playable_bank(bank_file()));
    std::vector<std::uint32_t> playing;
    std::mt19937 random(1);
    int wrong = 0;

    {
        const openrac::JoiningThread mixer([&] {
            // As fast as it goes, until the game has seen all it waits for.
            while (!leave) {
                mix(*core, 240);
                std::this_thread::yield();
            }
        });

        // A game that starts, changes and stops sounds, and loads a second bank now and then.
        for (int i = 0; i < 20'000; ++i) {
            const auto sound = static_cast<std::int32_t>(random() % 7);
            const std::uint32_t handle = registry.play(bank, sound, {kFull, kOwnPan, 0, 0});

            // One it started plays, whatever the mixer has done since, unless it ended by itself.
            if (handle != 0) {
                registry.set_params(handle, 1, {kFull / 2, 0, 0, 0});
                registry.stop(handle);
                playing.push_back(handle);
            }

            if (i % 500 == 0) {
                const std::uint32_t second = registry.add_bank(make_playable_bank(bank_file()));

                wrong += second == 0 || registry.play(second, 0, {kFull, kOwnPan, 0, 0}) == 0;
                registry.unload_bank(second);
            }

            registry.tick();
            // Those that are over stay over: the list only shrinks.
            std::erase_if(playing, [&](std::uint32_t h) { return !registry.playing(h); });
        }

        // Ends when the last release is over; a stop that got lost would hang it, and CTest's limit
        // ends the test.
        while (!playing.empty()) {
            registry.tick();
            std::erase_if(playing, [&](std::uint32_t h) { return !registry.playing(h); });
            std::this_thread::yield();
        }

        leave = true;
    }

    CHECK(wrong == 0);
    CHECK(core->events.lost() == 0);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    every_answer_is_held();
    a_mixer_that_stands_still();
    more_banks_than_can_be_lent();
    an_end_from_before_a_save_state();
    a_mixer_on_its_own_thread();

    return openrac::test::result();
}
