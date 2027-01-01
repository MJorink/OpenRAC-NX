// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The player's volume of each kind of sound, and what comes after the mix (taunter/mix/mixer.h,
// taunter/mix/master.h): at 100 the mix is the one it was without them; each turns its own kind down, its
// part of the reverb with it, and no other; and the player's choice of filter.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include "taunter/mix/master.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::WholeCore;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

// Loads a bank with sounds in the groups the games use, long and short, with the reverb and without.
std::uint32_t load_bank(WholeCore& core) {
    constexpr std::array<BankSound, 6> kSounds{
        BankSound{.lasts = Lasts::LongRelease, .reverb = true},
        BankSound{.lasts = Lasts::Once, .group = 3},
        BankSound{.lasts = Lasts::LongRelease, .group = 4, .reverb = true},
        BankSound{.lasts = Lasts::Once, .group = 1, .reverb = true},
        BankSound{.group = 2},
        BankSound{.lasts = Lasts::LongRelease, .group = 6, .reverb = true},
    };

    return core.registry.add_bank(test::make_playable_bank(test::sounds::make_bank(kSounds)));
}

// Asks both of `cores` for the same thing, as `random` has it.
void ask(
    std::span<const std::unique_ptr<WholeCore>> cores,
    std::uint32_t bank,
    std::uint32_t sector,
    std::mt19937& random
) {
    const std::uint32_t what = random() % 24;
    const auto number = static_cast<std::int32_t>(random() % 0x400);
    const auto group = static_cast<std::int32_t>(random() % 7);

    for (const std::unique_ptr<WholeCore>& core : cores) {
        // Sounds the most.
        if (what < 14) {
            core->registry
                .play(bank, number % 6, {0x200 + number / 2, number % 360, number * 4, 0});
        } else if (what < 17) {
            core->recordings.play(
                {.sector = sector,
                 .volume = number,
                 .group = 1 + number % 2,
                 .loop = number % 3 == 0}
            );
        } else if (what == 17) {
            core->registry.set_group_volume(static_cast<std::size_t>(group), 0x300 + number / 4);
        } else if (what == 18) {
            core->registry.pause_groups(1u << group);
        } else if (what < 21) {
            core->registry.continue_groups(0x7F);
        } else if (what == 21) {
            core->registry.set_reverb(number % 10, number * 16, number % 128, 60);
        } else if (what == 22 && number < 0x100) {
            core->registry.stop_all();
            core->recordings.stop(0);
        }
    }
}

// Checks that with every volume at 100 the buses change nothing: a crowded minute with each group on its
// own bus, against the same on one bus, which is the mix as it was before the buses had volumes. Only the
// order the floats are added in is another, and with it their last bits.
void at_100_the_mix_is_the_same(std::uint32_t sector) {
    const std::array<std::unique_ptr<WholeCore>, 2> cores{
        std::make_unique<WholeCore>(Filter::Clean),
        std::make_unique<WholeCore>(Filter::Clean, true, test::kOneBus)
    };
    std::mt19937 random(1);
    const std::uint32_t bank = load_bank(*cores[0]);
    float furthest = 0.0f;
    float loudest = 0.0f;
    std::size_t different = 0;

    CHECK(load_bank(*cores[1]) == bank);

    // As the settings are by default.
    for (const Bus bus : {Bus::Effects, Bus::Music, Bus::Speech}) {
        cores[0]->mixer.mixer().set_volume(bus, 100 / 100.0f);
    }

    // A hundred blocks a second.
    for (int n = 0; n < 6000; ++n) {
        // Every other time.
        if (random() % 2 == 0) {
            ask(cores, bank, sector, random);
        }

        for (const std::unique_ptr<WholeCore>& core : cores) {
            core->mix.clear();
            core->block(480);
        }

        for (std::size_t i = 0; i < 960; ++i) {
            const float apart = std::abs(cores[0]->mix[i] - cores[1]->mix[i]);

            furthest = std::max(furthest, apart);
            loudest = std::max(loudest, std::abs(cores[1]->mix[i]));
            different += apart != 0.0f ? 1 : 0;
        }
    }

    // For docs/taunter/PROGRESS.md.
    std::printf(
        "at 100: %.1f %% of the numbers differ, by %.3g at most, the loudest being %.2f: %.1f dB\n",
        static_cast<double>(different) / (6000.0 * 960.0) * 100.0,
        static_cast<double>(furthest),
        static_cast<double>(loudest),
        20.0 * std::log10(static_cast<double>(furthest / loudest))
    );
    CHECK(loudest > 1.0f && furthest < loudest * 1e-6f);
}

// Returns the loudest of the last `frames` frames of `core`'s mix.
float loudness(const WholeCore& core, std::size_t frames) {
    float most = 0.0f;

    // Either side.
    for (const float sample : std::span(core.mix).last(frames * 2)) {
        most = std::max(most, std::abs(sample));
    }

    return most;
}

// Checks each volume on a sound of its kind, on a recording of it, and on what is not its kind.
void each_volume_has_its_kind(std::uint32_t sector) {
    // A sound of the bank or a recording, and its bus.
    struct Case {
        std::int32_t sound;  // -1 for a recording.
        std::int32_t group;  // The recording's.
        Bus bus;             // Where it is.
    };

    constexpr std::array<Case, 6> kCases{{
        {0, 0, Bus::Effects},
        {4, 0, Bus::Speech},
        {5, 0, Bus::Speech},
        {-1, 1, Bus::Music},
        {-1, 2, Bus::Speech},
        {-1, 6, Bus::Speech},
    }};

    for (const Case& kind : kCases) {
        // With the volume of each bus down in turn.
        for (const Bus down : {Bus::Effects, Bus::Music, Bus::Speech}) {
            const auto core = std::make_unique<WholeCore>(Filter::Clean);
            const std::uint32_t bank = load_bank(*core);

            core->registry.set_reverb(4, 0x4000, 0, 0);

            if (kind.sound >= 0) {
                core->registry.play(bank, kind.sound, {0x400, -1, 0, 0});
            } else {
                core->recordings.play(
                    {.sector = sector, .volume = 0x400, .group = kind.group, .loop = true}
                );
            }

            // Until the reverb is as loud as it gets.
            core->run(144'000);
            const float before = loudness(*core, 9600);

            core->mixer.mixer().set_volume(down, 0.5f);
            // The reverb has forgotten the louder one after two seconds, but for a hundredth.
            core->run(120'000);
            const float after = loudness(*core, 9600);
            const float expected = down == kind.bus ? before * 0.5f : before;

            CHECK(before > 0.09f && std::abs(after - expected) < before * 0.02f);
            core->mixer.mixer().set_volume(down, 0.0f);
            core->run(400'000);
            CHECK((loudness(*core, 9600) < 1e-5f) == (down == kind.bus));
        }
    }
}

// Checks that the player's filter is the one that reads from then on, sounds and recordings alike.
void the_filter_is_the_players(std::uint32_t sector) {
    // Mixes with one that starts as `first` and is then told `then`.
    const auto mix = [sector](Filter first, Filter then) {
        const auto core = std::make_unique<WholeCore>(first);
        const std::uint32_t bank = load_bank(*core);

        core->mixer.mixer().set_filter(then);
        core->registry.play(bank, 4, {0x400, -1, 500, 0});
        core->recordings.play({.sector = sector, .volume = 0x400, .group = 1});
        core->run(9600);

        return core->mix;
    };
    const std::vector<float> clean = mix(Filter::Clean, Filter::Clean);
    const std::vector<float> original = mix(Filter::Original, Filter::Original);

    CHECK(clean != original);
    CHECK(mix(Filter::Clean, Filter::Original) == original);
    CHECK(mix(Filter::Original, Filter::Clean) == clean);
}

// Checks that the game's sounds and the recordings can have a filter each.
void each_kind_has_its_filter(std::uint32_t sector) {
    // Mixes a sound of the bank or a recording with `game` and `rest`.
    const auto mix = [sector](bool recording, Filter game, Filter rest) {
        const auto core = std::make_unique<WholeCore>(Filter::Clean);
        const std::uint32_t bank = load_bank(*core);

        core->mixer.mixer().set_filters(game, rest);

        if (recording) {
            core->recordings.play({.sector = sector, .volume = 0x400, .group = 1});
        } else {
            core->registry.play(bank, 4, {0x400, -1, 500, 0});
        }

        core->run(9600);

        return core->mix;
    };

    // Each by its own, whatever the other has.
    for (const bool recording : {false, true}) {
        const std::vector<float> clean = mix(recording, Filter::Clean, Filter::Clean);
        const std::vector<float> original = mix(recording, Filter::Original, Filter::Original);

        CHECK(clean != original);
        CHECK(mix(recording, Filter::Original, Filter::Clean) == (recording ? clean : original));
        CHECK(mix(recording, Filter::Clean, Filter::Original) == (recording ? original : clean));
    }
}

// Checks the player's volume of everything: at 1 nothing is touched, a new one is there
// after 5 ms and nowhere jumps.
void the_volume_of_everything() {
    const auto master = std::make_unique<Master>();
    std::vector<float> mix(960, 0.5f);
    std::vector<float> all;

    master->turn_down(mix, 1.0f);
    CHECK(std::ranges::all_of(mix, [](float sample) { return sample == 0.5f; }));

    // Muted, and heard again.
    for (const float volume : {0.0f, 1.0f, 0.3f}) {
        std::ranges::fill(mix, 0.5f);
        master->turn_down(mix, volume);
        all.insert(all.end(), mix.begin(), mix.end());
        CHECK(std::abs(mix.back() - 0.5f * volume) < 1e-6f);
    }

    float steepest = 0.0f;

    for (std::size_t n = 2; n < all.size(); ++n) {
        steepest = std::max(steepest, std::abs(all[n] - all[n - 2]));
    }

    CHECK(steepest < 0.01f);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    // Two seconds of a tone with whole waves in it.
    const std::uint32_t sector = test::put_vag(
        assets::encode_adpcm(test::sounds::sine(450.0, 44'100, 88'200, 0.4), false), 44'100
    );

    at_100_the_mix_is_the_same(sector);
    each_volume_has_its_kind(sector);
    the_filter_is_the_players(sector);
    each_kind_has_its_filter(sector);
    the_volume_of_everything();

    return test::result();
}
