// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mods' and the menu's sounds on the new mixer: the mods' as loud as they are, with their
// limits; the menu's as the library makes them, while the game is held too; and neither with a click.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <span>
#include <vector>

#include "taunter/api/effects.h"
#include "taunter/control/menu_sounds.h"
#include "taunter/control/mod_sounds.h"
#include "taunter/library/ui_sounds.h"
#include "taunter/sequencer/volume.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::WholeCore;

namespace {

constexpr std::size_t kBlock = 480;

// Returns the root of the mean square of `mix`.
double loudness(std::span<const float> mix) {
    double sum = 0.0;

    for (const float sample : mix) {
        sum += static_cast<double>(sample) * sample;
    }

    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(mix.size(), 1)));
}

// Returns the largest step from one frame to the next on the left side of `mix`.
double steepest(std::span<const float> mix) {
    double most = 0.0;

    for (std::size_t n = 2; n < mix.size(); n += 2) {
        most = std::max(most, std::abs(static_cast<double>(mix[n]) - mix[n - 2]));
    }

    return most;
}

// Mixes `blocks` blocks of `core`. Returns what came of them.
std::vector<float> mix(WholeCore& core, int blocks) {
    const std::size_t from = core.mix.size();

    for (int n = 0; n < blocks; ++n) {
        core.block(kBlock);
    }

    return {core.mix.begin() + static_cast<std::ptrdiff_t>(from), core.mix.end()};
}

// A mod's sound is its samples times its volume, at any rate and pitch, up to full scale of its own.
void mods_as_they_are() {
    const auto owned = std::make_unique<WholeCore>(Filter::Clean);
    WholeCore& core = *owned;
    GameCalls calls;
    EngineModSounds mods(core.mixer.board(), calls, core.mixer.mixer().effects());

    struct Case {
        std::uint32_t rate;
        int channels;
        float volume;
        float pitch;
        bool loop;
    };

    for (const Case& c :
         {Case{44'100, 1, 1.0f, 1.0f, false},
          Case{22'050, 2, 0.5f, 1.5f, true},
          Case{48'000, 1, 2.0f, 0.5f, true},
          Case{8'000, 1, 1.0f, 1.0f, false},
          // Past what a bank sound can have.
          Case{48'000, 1, 0.7f, 8.0f, true}}) {
        // 200 Hz as it is heard, whatever the speed.
        const double hertz = 200.0 / static_cast<double>(c.pitch);
        const std::vector<std::int16_t> one =
            test::sounds::sine(hertz, c.rate, c.rate * std::size_t{2}, 0.2);
        std::vector<std::int16_t> samples;

        for (const std::int16_t sample : one) {
            samples.insert(samples.end(), static_cast<std::size_t>(c.channels), sample);
        }

        const int is = mods.add(samples, c.channels, c.rate);
        const std::uint32_t now = mods.play(is, c.volume, c.pitch, c.loop);
        // A sine's loudness, 0.2 at its peak.
        const double expected = 0.2 / std::numbers::sqrt2 * static_cast<double>(c.volume);

        CHECK(now != 0);
        const std::vector<float> fresh = mix(core, 20);

        CHECK(std::abs(loudness(fresh) / expected - 1.0) < 0.01);
        CHECK(test::sounds::find_tone(fresh, 200.0).over_rest_db > 30.0);

        // Turned down, then stopped.
        CHECK(mods.set(now, c.volume / 4.0f, c.pitch));
        CHECK(std::abs(loudness(mix(core, 20)) / loudness(fresh) - 0.25) < 0.02);
        mods.stop(now);
        CHECK(!mods.set(now, -1.0f, 1.0f));
        (void)mix(core, 2);
        CHECK(loudness(mix(core, 2)) == 0.0);
    }
}

// Sixteen at once and no more, also right after they were stopped and before any mixer has seen it; and one that
// ends by itself makes room.
void mods_limits() {
    const auto owned = std::make_unique<WholeCore>(Filter::Clean);
    WholeCore& core = *owned;
    GameCalls calls;
    EngineModSounds mods(core.mixer.board(), calls, core.mixer.mixer().effects());
    const int sound = mods.add(std::vector<std::int16_t>(2'000, 100), 1, 48'000);

    for (int round = 0; round < 3; ++round) {
        std::array<std::uint32_t, kModVoices> voices{};

        for (std::uint32_t& voice : voices) {
            voice = mods.play(sound, 1.0f, 1.0f, round != 2);
            CHECK(voice != 0);
        }

        CHECK(mods.play(sound, 1.0f, 1.0f, false) == 0);

        // The last ones play to their end.
        for (const std::uint32_t voice : voices) {
            if (round != 2) {
                mods.stop(voice);
            }
        }
    }

    (void)mix(core, 10);
    CHECK(mods.play(sound, 1.0f, 1.0f, false) != 0);
    CHECK(mods.play(sound + 1, 1.0f, 1.0f, false) == 0 && mods.play(-1, 1.0f, 1.0f, false) == 0);
    CHECK(mods.set(0, -1.0f, 1.0f) == false);
}

// Held, a mod's sound stands and goes on from there; it follows the volume of the game's effects; and nothing of it
// clicks.
void mods_go_with_the_game() {
    const auto owned = std::make_unique<WholeCore>(Filter::Clean);
    WholeCore& core = *owned;
    GameCalls calls;
    EngineModSounds mods(core.mixer.board(), calls, core.mixer.mixer().effects());
    const std::vector<std::int16_t> samples = test::sounds::sine(100.0, 48'000, 48'000, 0.3);
    const std::uint32_t voice = mods.play(mods.add(samples, 1, 48'000), 1.0f, 1.0f, true);
    const double own = 0.3 * 2.0 * std::numbers::pi * 100.0 / 48'000.0;
    const std::vector<float> plays = mix(core, 20);

    core.held = true;
    (void)mix(core, 1);
    CHECK(loudness(mix(core, 20)) == 0.0);
    core.held = false;
    (void)mix(core, 1);
    CHECK(std::abs(loudness(mix(core, 20)) / loudness(plays) - 1.0) < 0.02);
    // The library squares it.
    core.registry.set_group_volume(0, kFullVolume / 2);
    (void)mix(core, 1);
    CHECK(std::abs(loudness(mix(core, 20)) / loudness(plays) - 0.25) < 0.01);
    core.registry.set_group_volume(0, kFullVolume);
    mods.stop(voice);
    (void)mix(core, 5);
    // From its first frame, which is silent, to its last.
    CHECK(steepest(core.mix) < own * 2.5);
}

// A mod's sound with a place comes from there, begins with the tick, goes where it is moved without a click, and has the
// effect the mod puts on it, and no other sound has.
void mods_from_a_place() {
    const auto owned = std::make_unique<WholeCore>(Filter::Clean);
    WholeCore& core = *owned;
    GameCalls calls;
    EngineModSounds mods(core.mixer.board(), calls, core.mixer.mixer().effects());
    const int sound = mods.add(test::sounds::sine(5'000.0, 48'000, 48'000, 0.3), 1, 48'000);
    const auto side = [&core](std::size_t which) {
        const std::vector<float> heard = mix(core, 20);
        std::vector<float> one;

        for (std::size_t n = which; n < heard.size(); n += 2) {
            one.push_back(heard[n]);
        }

        return loudness(one);
    };
    const SoundSpot right{.placed = true, .direction = {20.0f, 0.0f, 0.0f}};
    const SoundSpot left{.placed = true, .direction = {-20.0f, 0.0f, 0.0f}};
    const std::uint32_t voice = mods.play_at(sound, {.loop = true}, right, 0.5f);

    CHECK(voice != 0 && side(0) == 0.0 && mods.set(voice, -1.0f, 1.0f));
    mods.ticked();
    (void)mix(core, 2);
    const double loud = side(1);

    CHECK(loud > side(0) * 3.0 && loud > 0.05);
    CHECK(mods.place(voice, left, 0.5f));
    (void)mix(core, 5);
    CHECK(side(0) > side(1) * 3.0);
    // As the pitch is: it does not step on its way.
    CHECK(steepest(core.mix) < 0.3 * 2.0 * std::numbers::pi * 5'000.0 / 48'000.0 * 1.1);

    // Behind a wall, and out again.
    CHECK(mods.effects() == 0 && mods.set_effect(voice, 1, 1.0f));
    CHECK(mods.effects() == effects_named("occlusion"));
    (void)mix(core, 30);
    CHECK(side(0) < loud * 0.1);
    CHECK(mods.set_effect(voice, 0, 1.0f));
    (void)mix(core, 30);
    CHECK(std::abs(side(0) / loud - 1.0) < 0.05);
    CHECK(!mods.set_effect(voice, 99, 1.0f) && !mods.set_effect(voice + 1, 1, 1.0f));
    mods.stop(voice);
    (void)mix(core, 2);

    // As far as it can be from its first frame on, since it was said before the tick.
    const std::uint32_t far = mods.play_at(sound, {}, right, 1.0f);

    CHECK(mods.set_effect(far, 2, 1.0f));
    mods.ticked();
    CHECK(loudness(mix(core, 25)) == 0.0);
    CHECK(loudness(mix(core, 50)) > 0.0);
    mods.stop(far);
    (void)mix(core, 100);

    // Stopped before it began, and one that is nowhere with an effect.
    mods.stop(mods.play_at(sound, {}, right, 1.0f));
    mods.ticked();
    CHECK(loudness(mix(core, 5)) == 0.0);
    CHECK(mods.set_effect(mods.play(sound, 1.0f, 1.0f, false), 4, 1.0f));
    (void)mix(core, 30);
    CHECK(loudness(mix(core, 20)) < 0.05);
    CHECK(!mods.place(0, right, 1.0f));
}

// Each of the menu's sounds is what the library mixes by itself, to a sample's last bits, with the game held and
// not; and a second one of a kind takes the place of the first.
void menu_as_made() {
    using audio::ui_sounds::Sound;
    const auto owned = std::make_unique<WholeCore>(Filter::Clean);
    WholeCore& core = *owned;

    for (const Sound sound :
         {Sound::Confirm,
          Sound::Back,
          Sound::Denied,
          Sound::Page,
          Sound::InfobotOpen,
          Sound::Click}) {
        std::vector<float> made(kBlock * 2 * 80);

        audio::ui_sounds::reset();
        audio::ui_sounds::play(sound);
        audio::ui_sounds::mix(made);

        for (const bool held : {false, true}) {
            MenuSounds menu(core.mixer.board());

            core.held = held;
            (void)mix(core, 2);
            audio::ui_sounds::play(sound);
            const std::vector<float> heard = mix(core, 80);
            double off = 0.0;

            for (std::size_t n = 0; n < heard.size(); ++n) {
                off = std::max(off, std::abs(static_cast<double>(heard[n]) - made[n]));
            }

            // Its clean filter leaves a sample at its own speed as it is, but for its noise, which is new
            // each time it is made.
            CHECK(loudness(heard) > 0.0 && std::abs(loudness(heard) / loudness(made) - 1.0) < 0.05);
            CHECK(sound == Sound::InfobotOpen || off < 0.002);
            // Not through the old way as well.
            CHECK(!audio::ui_sounds::sounding());
        }
    }

    core.held = false;
}

// The menu's volume is its own bus's, and a held arrow's sounds do not pile up.
void menu_volume() {
    using audio::ui_sounds::Sound;
    const auto owned = std::make_unique<WholeCore>(Filter::Clean);
    WholeCore& core = *owned;
    MenuSounds menu(core.mixer.board());

    audio::ui_sounds::reset();
    audio::ui_sounds::play(Sound::Confirm);
    const double one = loudness(mix(core, 30));

    core.mixer.mixer().set_volume(Bus::Menu, 0.5f);
    audio::ui_sounds::play(Sound::Confirm);
    CHECK(std::abs(loudness(mix(core, 30)) / one - 0.5) < 0.05);
    core.mixer.mixer().set_volume(Bus::Menu, 1.0f);

    std::vector<float> many;

    // Fifty of them, three blocks apart.
    for (int n = 0; n < 50; ++n) {
        audio::ui_sounds::play(Sound::Confirm);
        const std::vector<float> part = mix(core, 3);

        many.insert(many.end(), part.begin(), part.end());
    }

    CHECK(*std::ranges::max_element(many) < 0.2f);
}

}  // namespace

int main() {
    mods_as_they_are();
    mods_limits();
    mods_go_with_the_game();
    mods_from_a_place();
    menu_as_made();
    menu_volume();

    return test::result();
}
