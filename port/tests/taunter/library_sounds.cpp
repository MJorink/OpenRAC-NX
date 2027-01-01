// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The console's sound library as the game knows it, on banks made here and through the whole core: a tone played and
// stopped, the grains that skip and end, copies that give way, groups paused and turned down, and a bank taken away.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "taunter/sequencer/volume.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using assets::Grain;
using assets::GrainType;
using test::sounds::control_grain;
using test::sounds::ScriptSound;

namespace {

// The frames of one script tick.
constexpr std::size_t kTick = 200;

// A looping tone at full level, with a release of a moment.
Grain tone(
    std::int32_t delay = 0,
    std::uint16_t adsr2 = 0x1FC0,
    std::int8_t priority = 64,
    std::uint16_t adsr1 = 0x000F
) {
    return test::sounds::tone_grain(
        {.priority = priority,
         .volume = 127,
         .center_note = -60,
         .adsr1 = adsr1,
         .adsr2 = adsr2,
         .sample_offset = test::sounds::kLoopingSample},
        delay
    );
}

// A core with one bank.
class Library {
public:
    // Its sounds have the scripts of `sounds`.
    explicit Library(const std::vector<ScriptSound>& sounds)
        : bank(core->registry.add_bank(
              test::make_playable_bank(test::sounds::make_script_bank(sounds))
          )) {}

    // Plays sound `sound`. Returns its handle.
    [[nodiscard]] std::uint32_t play(std::int32_t sound = 0) const {
        return core->registry.play(bank, sound, {kFullVolume, kOwnPan, 0, 0});
    }

    // Returns the loudest sample of the next `ticks` script ticks.
    [[nodiscard]] float loudest(std::size_t ticks) const {
        const std::vector<float> mix = heard(ticks);

        return std::ranges::max(mix);
    }

    // Returns the mix of the next `ticks` script ticks.
    [[nodiscard]] std::vector<float> heard(std::size_t ticks) const {
        const std::size_t from = core->mix.size();

        core->run(ticks * kTick);

        return {core->mix.begin() + static_cast<std::ptrdiff_t>(from), core->mix.end()};
    }

    // Returns how many voices play.
    [[nodiscard]] std::size_t voices() const {
        std::size_t count = 0;

        for (std::size_t n = 0; n < kGameVoices; ++n) {
            count += core->mixer.mixer().active(n) ? 1 : 0;
        }

        return count;
    }

    std::unique_ptr<test::WholeCore> core =
        std::make_unique<test::WholeCore>(Filter::Clean);  // What plays it.
    std::uint32_t bank;                                    // Its handle.
};

// Checks the volume of each side for a pan, and that a group's is squared.
void volume_and_pan() {
    // Ahead: equal on both sides; 90 degrees: all right; 270: all left.
    const auto ahead = sides_of({127, 0}, {127, 0});
    const auto right = sides_of({127, 90}, {127, 0});
    const auto left = sides_of({127, 0}, {127, 270});

    CHECK(ahead[0] == ahead[1] && ahead[0] > 20'000);
    CHECK(right[0] == 0 && right[1] > 32'000);
    CHECK(left[1] == 0 && left[0] > 32'000);
    CHECK((sides_of({0, 0}, {127, 0}) == std::array<std::int16_t, 2>{0, 0}));

    // Half a group's volume is a quarter of the gain.
    const float full = gains_of(ahead, kFullVolume)[0];

    CHECK(std::abs(gains_of(ahead, kFullVolume / 2)[0] / full - 0.25f) < 0.001f);
    CHECK(gains_of(ahead, 0)[0] == 0.0f);
}

// Checks that a tone sounds while played, stops when told, and that bad handles play nothing.
void tone_on_and_off() {
    const Library library({{.grains = {tone()}}});
    const std::uint32_t sound = library.play();

    CHECK(sound != 0 && library.core->registry.playing(sound));
    CHECK(library.loudest(4) > 0.03f && library.voices() == 1);
    // The script is done (one grain) but its voice still plays.
    CHECK(library.core->registry.playing(sound));
    library.core->registry.stop(sound);
    (void)library.heard(200);
    CHECK(!library.core->registry.playing(sound) && library.voices() == 0);
    CHECK(library.play(7) == 0);
    CHECK(library.core->registry.play(library.bank + 1, 0, {}) == 0);
}

// Checks the register grains that skip a tone, and a grain delayed by ticks.
void registers_and_skips() {
    // r0 = 5, then "skip the next grain unless r0 == n": the tone plays when that is 5 and is skipped when it is 4.
    const auto script = [](std::int16_t number) {
        return ScriptSound{
            .grains = {
                control_grain(GrainType::SetRegister, {0, 5}),
                control_grain(GrainType::TestRegister, {0, 1, number}),
                tone(),
                control_grain(GrainType::Stop, {}, 100),
            }
        };
    };
    const Library library({script(5), script(4)});

    CHECK(library.play(0) != 0 && library.loudest(4) > 0.03f && library.voices() == 1);
    library.core->registry.stop_all();
    (void)library.heard(4);
    CHECK(library.play(1) != 0 && library.loudest(4) == 0.0f && library.voices() == 0);

    // A delayed grain runs on its tick: a key off after ten of them.
    const Library later({{.grains = {tone(), control_grain(GrainType::KeyOffVoices, {}, 10)}}});
    const std::uint32_t sound = later.play();

    CHECK(later.loudest(9) > 0.03f && later.voices() == 1);
    (void)later.heard(4);
    CHECK(later.voices() == 0 && later.loudest(4) == 0.0f);
    CHECK(!later.core->registry.playing(sound));
}

// Checks that a timed Stop ends a looping tone each time the sound is played, and leaves none behind.
void a_stop_grain_ends_looping_tones() {
    const Library library({{.grains = {tone(), control_grain(GrainType::Stop, {}, 24)}}});

    for (int play = 0; play < 4; ++play) {
        const std::uint32_t sound = library.play();

        CHECK(library.loudest(12) > 0.03f);
        CHECK(library.core->registry.playing(sound) && library.voices() == 1);
        (void)library.heard(200);
        CHECK(!library.core->registry.playing(sound) && library.voices() == 0);
        CHECK(library.loudest(4) == 0.0f);
    }
}

// Checks that a script that keeps starting looped tones which fade by themselves (Up Your Arsenal's arena crowd) does
// not use up the voices, so that a sound of low priority still plays.
void faded_tones_free_their_voices() {
    // A tone every 60 ticks, 0.25 s, each silent within 0.4 s.
    const Library library({
        {.grains =
             {control_grain(GrainType::LoopStart),
              tone(60, 0x4E40, 20),
              control_grain(GrainType::LoopEnd)},
         .flags = 1},
        {.grains = {tone(0, 0x1FC0, 0)}},
    });
    const std::uint32_t crowd = library.play(0);

    // 60 tones: more than there are voices.
    (void)library.heard(std::size_t{60} * 60);
    CHECK(library.core->registry.playing(crowd) && library.voices() <= 2);
    const std::uint32_t effect = library.play(1);

    (void)library.heard(4);
    CHECK(library.core->registry.playing(effect));
}

// Checks the limit of copies when the oldest gives way, and when none does.
void instance_limits() {
    const Library library({
        {.grains = {tone()}, .limit = 1, .flags = 8 | 0x20},
        {.grains = {tone()}, .limit = 1, .flags = 8},
    });
    const std::uint32_t first = library.play(0);
    const std::uint32_t second = library.play(0);

    CHECK(first != 0 && second != 0);
    (void)library.heard(200);
    CHECK(!library.core->registry.playing(first) && library.core->registry.playing(second));
    CHECK(library.play(1) != 0 && library.play(1) == 0);
}

// Checks that pausing a group and turning it down mute its sounds and no others, and that a bank taken away takes its
// sounds along.
void pausing_and_groups() {
    const Library library({{.grains = {tone()}, .group = 3}});
    Registry& registry = library.core->registry;
    const std::uint32_t sound = library.play();
    // Past its sharp start.
    (void)library.heard(8);
    const float before = library.loudest(8);

    CHECK(before > 0.03f);
    registry.pause_groups(1u << 3);
    // A fade of 5 ms.
    (void)library.heard(8);
    CHECK(library.loudest(8) == 0.0f && registry.playing(sound));
    registry.continue_groups(1u << 3);
    (void)library.heard(8);
    CHECK(std::abs(library.loudest(8) - before) < 0.001f);
    registry.set_group_volume(3, 0);
    (void)library.heard(8);
    CHECK(library.loudest(8) == 0.0f);
    registry.set_group_volume(3, kFullVolume);
    (void)library.heard(8);
    CHECK(std::abs(library.loudest(8) - before) < 0.001f);
    registry.unload_bank(library.bank);
    (void)library.heard(8);
    CHECK(!registry.playing(sound) && library.voices() == 0 && library.play() == 0);
}

// Checks that one sound is paused and goes on alone, and that this lets one go on whose group was paused.
void one_sound_has_one_pause() {
    // Both play the same looping tone, so that two are louder than one.
    const Library library({{.grains = {tone()}, .group = 3}});
    Registry& registry = library.core->registry;
    const std::uint32_t first = library.play();
    const std::uint32_t second = library.play();

    (void)library.heard(8);
    const float both = library.loudest(8);

    registry.pause(first, true);
    (void)library.heard(8);
    const float one = library.loudest(8);

    CHECK(one > 0.0f && one < both * 0.75f);
    registry.pause_groups(1u << 3);
    (void)library.heard(8);
    CHECK(library.loudest(8) == 0.0f);
    registry.pause(first, false);
    (void)library.heard(8);
    CHECK(std::abs(library.loudest(8) - one) < 0.001f);
    CHECK(registry.playing(first) && registry.playing(second));
    // One that is over is left alone.
    registry.stop_all();
    registry.pause(first, true);
    (void)library.heard(8);
    CHECK(library.voices() == 0);
}

// Checks that a script reads the register that the game sets for all of them.
void scripts_read_the_global_registers() {
    // -1 is the first: the tone is skipped unless that is 4.
    const Library library({{
        .grains = {
            control_grain(GrainType::TestRegister, {-1, 1, 4}),
            tone(),
            control_grain(GrainType::Stop, {}, 100),
        },
    }});
    Registry& registry = library.core->registry;

    (void)library.play();
    CHECK(library.loudest(8) == 0.0f);
    registry.set_register(0, 4);
    (void)library.play();
    CHECK(library.loudest(8) > 0.03f);
    // There are 32.
    registry.set_register(32, 4);
    registry.set_register(-1, 4);
    (void)library.heard(8);
}

// Checks that in mono a tone has all of its volume on both sides, wherever it is.
void mono_has_no_pan() {
    constexpr std::array<std::int16_t, 2> kAll{0x7FFE, 0x7FFE};

    CHECK(
        both_sides_of(127, 127) == kAll && (both_sides_of(127, 0) == std::array<std::int16_t, 2>{})
    );

    const Library library({{.grains = {tone()}, .pan = 90}});
    Registry& registry = library.core->registry;
    const auto sides = [&library] {
        (void)library.heard(8);
        const std::vector<float> mix = library.heard(8);
        std::array<float, 2> loudest{};

        for (std::size_t n = 0; n < mix.size(); ++n) {
            loudest[n % 2] = std::max(loudest[n % 2], std::abs(mix[n]));
        }

        return loudest;
    };

    (void)library.play();
    const std::array<float, 2> right = sides();

    CHECK(right[0] < 0.001f && right[1] > 0.03f);
    registry.stop_all();
    registry.set_mono(true);
    (void)library.play();
    const std::array<float, 2> both = sides();

    CHECK(both[0] == both[1] && std::abs(both[0] - right[1]) < 0.001f);
    registry.stop_all();
    registry.set_mono(false);
    (void)library.play();
    CHECK(sides()[0] < 0.001f);
}

// Checks that a pause holds the envelope where it was, in the attack and in the release.
void pausing_keeps_envelopes() {
    // An attack of 0.2 s and a release of about a third of a second.
    const std::vector<ScriptSound> sounds{
        {.grains = {tone(0, 0x1FC0 | 15, 64, 12 << 10 | 0xF)}, .group = 3}
    };
    const Library library(sounds);
    const Library reference(sounds);
    Registry& registry = library.core->registry;
    const std::uint32_t sound = library.play();

    CHECK(reference.play() != 0);
    // Paused before its first frame, and for as long as the output goes on: it begins at its attack.
    registry.pause_groups(1u << 3);
    CHECK(library.loudest(4) == 0.0f);
    registry.continue_groups(1u << 3);
    (void)library.heard(4);
    (void)reference.heard(4);
    const float level = library.loudest(4);

    CHECK(level > 0.0f && std::abs(level / reference.loudest(4) - 1.0f) < 0.05f);
    // Still far from its full level.
    (void)library.heard(100);
    CHECK(library.loudest(4) > level * 1.5f);

    // Nor does a release end in a pause.
    registry.stop(sound);
    (void)library.heard(4);
    registry.pause_groups(1u << 3);
    (void)library.heard(8);
    CHECK(library.loudest(400) == 0.0f && registry.playing(sound) && library.voices() == 1);
    registry.continue_groups(1u << 3);
    (void)library.heard(4);
    CHECK(library.loudest(4) > 0.0f);
    (void)library.heard(400);
    CHECK(!registry.playing(sound) && library.voices() == 0);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    volume_and_pan();
    tone_on_and_off();
    registers_and_skips();
    a_stop_grain_ends_looping_tones();
    faded_tones_free_their_voices();
    instance_limits();
    pausing_and_groups();
    one_sound_has_one_pause();
    scripts_read_the_global_registers();
    mono_has_no_pan();
    pausing_keeps_envelopes();

    return test::result();
}
