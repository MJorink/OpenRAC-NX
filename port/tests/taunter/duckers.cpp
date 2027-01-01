// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The duckers of the console's sound library (taunter/sequencer/duckers.h): the way down and back step by step, with the
// setting rac2 and rac3 have and the two of rac4; and through the whole core what they turn down and what not, when a
// message is paused, cut or held, after a save state, and beside the port's own ducking.

#include "taunter/sequencer/duckers.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "taunter/control/mod_sounds.h"
#include "taunter/control/snapshot.h"
#include "taunter/formats/adpcm.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::WholeCore;
using test::sounds::BankSound;

namespace {

// What rac2 and rac3 set: the messages turn groups 0, 1, 3, 4 and 5 down to 0.4. It is called half a second, and is 15 steps.
constexpr DuckerSetting kMessages{
    .source = 6, .targets = 0x3B, .level = 0x6666, .down = 0x8000, .up = 0x8000
};
constexpr std::int32_t kMusic = 1;
constexpr std::int32_t kScene = 2;
constexpr std::int32_t kMessage = 6;

// What is left of a group that is all the way down.
constexpr double kDown = 0.4 * 0.4;

// The frames of a step, and of a whole way with a few to spare.
constexpr std::size_t kStep = kDuckerStep;
constexpr std::size_t kWay = kStep * 18;

// Returns whether `a` is within a thousandth of `b`.
bool near(double a, double b) {
    return std::abs(a - b) < 1e-3;
}

// ---- The duckers alone ----

// Checks the way down, step by step, the way back, and which groups go.
void down_and_back() {
    Duckers duckers;

    CHECK(duckers.resting());
    duckers.set(0, kMessages);
    CHECK(!duckers.resting());
    CHECK(duckers.step(1u << kMusic) == 0 && duckers.gain(1) == 1.0f);

    // 2,621 of 65,536 a step: the library's own number.
    for (int n = 1; n <= 15; ++n) {
        const double level = 1.0 - n * 2'621.0 / 65'536.0;

        CHECK(duckers.step(1u << kMessage) == 0x3B);
        CHECK(near(duckers.gain(1), level * level));
    }

    // The sixteenth is what is left of the way, and then it stays.
    CHECK(duckers.step(1u << kMessage) == 0x3B && near(duckers.gain(0), kDown));
    CHECK(duckers.step(1u << kMessage) == 0);

    for (const std::size_t group : {0u, 1u, 3u, 4u, 5u}) {
        CHECK(near(duckers.gain(group), kDown));
    }

    for (const std::size_t group : {2u, 6u, 7u, 14u, 15u}) {
        CHECK(duckers.gain(group) == 1.0f);
    }

    int back = 0;

    while (duckers.step(0) != 0) {
        ++back;
    }

    CHECK(back == 16 && duckers.gain(1) == 1.0f);
}

// Checks two duckers on the same groups, as rac4 has them: the lower one counts.
void the_lower_one_counts() {
    Duckers duckers;

    const auto steps = [&duckers](std::uint32_t sounding) {
        for (int n = 0; n < 20; ++n) {
            duckers.step(sounding);
        }

        return duckers.gain(1);
    };

    duckers.set(0, kMessages);
    duckers.set(1, {.source = 7, .targets = 0x3B, .level = 0x8CCC, .down = 0x8000, .up = 0x8000});
    CHECK(near(steps(1u << 6 | 1u << 7), kDown));
    CHECK(near(steps(1u << 7), 0.55 * 0.55));
    CHECK(steps(0) == 1.0f);
}

// Checks a way without time, a ducker that is set again or taken away on its way, and a group there is not.
void set_and_taken_away() {
    Duckers duckers;

    duckers.set(3, {.source = 6, .targets = 0xFFFF, .level = 0x8000});
    duckers.step(1u << 6);
    CHECK(duckers.gain(1) == 0.25f && duckers.gain(14) == 0.25f && duckers.gain(15) == 1.0f);
    // Set again it starts from the top.
    duckers.set(3, kMessages);
    duckers.step(1u << 6);
    CHECK(duckers.gain(1) > 0.9f && duckers.gain(2) == 1.0f);
    // Taken away, its groups are back at the next step, and then there is nothing to do.
    duckers.set(3, {});
    CHECK(!duckers.resting());
    duckers.step(1u << 6);
    CHECK(duckers.gain(1) == 1.0f && duckers.resting());
}

// ---- Through the core ----

// A core with a level sound in every group on the disc and in a bank.
class Game {
public:
    // One with that ducker, or with none.
    explicit Game(bool ducks = true) {
        std::vector<BankSound> sounds;

        for (std::uint8_t group = 0; group < kVolumeGroups; ++group) {
            sounds.push_back({.group = group});
        }

        m_bank =
            core().registry.add_bank(test::make_playable_bank(test::sounds::make_bank(sounds)));

        if (ducks) {
            core().registry.set_ducker(0, kMessages);
        }
    }

    // Returns the core.
    [[nodiscard]] WholeCore& core() const { return *m_core; }

    // Plays the recording in `group`. Returns the stream.
    [[nodiscard]] std::uint32_t stream(std::int32_t group) const {
        return core().recordings.play(
            {.sector = m_sector, .volume = 0x400, .group = group, .loop = true}
        );
    }

    // Plays the bank's sound of `group`. Returns the sound.
    [[nodiscard]] std::uint32_t sound(std::int32_t group) const {
        return core().registry.play(m_bank, group, {0x400, -1, 0, 0});
    }

    // Mutes `group`: a ducker goes by what plays, not by how loud it is.
    void mute(std::size_t group) const { core().registry.set_group_volume(group, 0); }

    // Mixes `frames` frames, and then some more. Returns how loud those are.
    [[nodiscard]] double after(std::size_t frames) const {
        core().run(frames);
        const std::size_t from = core().mix.size();

        core().run(4'800);
        double sum = 0.0;

        for (const float sample : std::span(core().mix).subspan(from)) {
            sum += static_cast<double>(sample) * sample;
        }

        return std::sqrt(sum / static_cast<double>(core().mix.size() - from));
    }

private:
    std::unique_ptr<WholeCore> m_core = std::make_unique<WholeCore>(Filter::Clean);  // The core.
    std::uint32_t m_bank = 0;                                                        // Its bank.
    // Two seconds of a tone.
    std::uint32_t m_sector = test::put_vag(
        assets::encode_adpcm(test::sounds::sine(441.0, 44'100, 88'200, 0.3), false), 44'100
    );
};

// Checks what a message does to one other thing that plays: a stream, or a bank's sound, of `group`.
void what_a_message_turns_down() {
    for (const bool stream : {true, false}) {
        for (std::int32_t group = 0; group < 8; ++group) {
            // The message itself.
            if (group == kMessage) {
                continue;
            }

            const Game game;

            game.mute(kMessage);
            CHECK((stream ? game.stream(group) : game.sound(group)) != 0);
            const double before = game.after(4'800);
            const std::uint32_t message = game.stream(kMessage);
            const double left = (0x3B >> group & 1) != 0 ? kDown : 1.0;

            CHECK(message != 0 && before > 0.01);
            CHECK(std::abs(game.after(kWay) / before - left) < 0.01);
            game.core().recordings.stop(message);
            CHECK(std::abs(game.after(kWay) / before - 1.0) < 0.01);
        }
    }
}

// Checks that a sound of the bank in the messages' group does it as well, until it is stopped; and that a scene's
// recording does not.
void who_turns_down() {
    const Game game;

    game.mute(kMessage);
    CHECK(game.stream(kMusic) != 0);
    const double before = game.after(4'800);
    const std::uint32_t sound = game.sound(kMessage);

    CHECK(
        near(game.after(kWay) / before, kDown) || std::abs(game.after(0) / before - kDown) < 0.01
    );
    game.core().registry.stop(sound);
    CHECK(std::abs(game.after(kWay) / before - 1.0) < 0.01);

    game.mute(kScene);
    CHECK(game.stream(kScene) != 0);
    CHECK(std::abs(game.after(kWay) / before - 1.0) < 0.01);
}

// Checks a message that is paused, by itself or with its group: the music comes back until it goes on.
void a_message_that_waits() {
    const Game game;

    game.mute(kMessage);
    CHECK(game.stream(kMusic) != 0);
    const double before = game.after(4'800);
    const std::uint32_t message = game.stream(kMessage);

    const auto level = [&] {
        return game.after(kWay) / before;
    };

    CHECK(std::abs(level() - kDown) < 0.01);
    game.core().recordings.pause(message, true);
    CHECK(std::abs(level() - 1.0) < 0.01);
    game.core().recordings.pause(message, false);
    CHECK(std::abs(level() - kDown) < 0.01);
    game.core().registry.pause_groups(1u << kMessage);
    CHECK(std::abs(level() - 1.0) < 0.01);
    game.core().registry.continue_groups(1u << kMessage);
    CHECK(std::abs(level() - kDown) < 0.01);
}

// Checks that in a hold the duckers stand still like everything, and go on from there.
void in_a_hold() {
    const Game game;
    const Game free;

    for (const Game* const each : {&game, &free}) {
        each->mute(kMessage);
        CHECK(each->stream(kMusic) != 0);
        CHECK(each->after(4'800) > 0.01);
        CHECK(each->stream(kMessage) != 0);
        each->core().run(kStep * 5);
    }

    // Half way, for a second.
    game.core().held = true;
    game.core().run(48'000);
    game.core().held = false;
    // Past the way out of the hold.
    const double with = game.after(kStep);

    CHECK(std::abs(with / free.after(kStep) - 1.0) < 0.05);
}

// Checks that a ducker outlives a save state, though that does not hold it; and that nothing is down right after.
void after_a_save_state() {
    const Game game;
    std::vector<std::uint8_t> state(kSnapshotBytes);

    game.mute(kMessage);
    CHECK(game.stream(kMusic) != 0 && game.stream(kMessage) != 0);
    CHECK(game.after(kWay) > 0.0);
    CHECK(game.core().registry.save_snapshot(state));
    CHECK(game.core().registry.load_snapshot(state, test::make_playable_bank));
    game.core().recordings.stop(0);
    game.core().run(4'800);
    CHECK(game.stream(kMusic) != 0);
    const double before = game.after(4'800);

    CHECK(game.stream(kMessage) != 0);
    CHECK(std::abs(game.after(kWay) / before - kDown) < 0.01);
}

// Checks that a mod's sound goes with the game's effects here too.
void a_mods_sound() {
    const Game game;
    WholeCore& core = game.core();
    GameCalls calls;
    EngineModSounds mods(core.mixer.board(), calls, core.mixer.mixer().effects());
    const int tone = mods.add(test::sounds::sine(300.0, 48'000, 48'000, 0.3), 1, 48'000);

    game.mute(kMessage);
    CHECK(mods.play(tone, 1.0f, 1.0f, true) != 0);
    const double before = game.after(4'800);

    CHECK(game.stream(kMessage) != 0);
    CHECK(std::abs(game.after(kWay) / before - kDown) < 0.01);
}

// Checks that nothing clicks on the way: no step of the mix is larger than the tone's own.
void no_step_on_the_way() {
    const Game game;

    game.mute(kMessage);
    CHECK(game.stream(kMusic) != 0);
    game.core().run(9'600);
    const std::size_t from = game.core().mix.size();

    game.core().run(9'600);
    const auto steepest = [&](std::size_t first) {
        const std::span<const float> mix = std::span<const float>(game.core().mix).subspan(first);
        float most = 0.0f;

        for (std::size_t n = 2; n < mix.size(); ++n) {
            most = std::max(most, std::abs(mix[n] - mix[n - 2]));
        }

        return most;
    };
    const float own = steepest(from);

    const std::uint32_t message = game.stream(kMessage);

    game.core().run(kWay);
    game.core().recordings.stop(message);
    game.core().run(kWay);
    CHECK(steepest(from) < own * 1.02f);
}

// Checks that without a ducker, as in rac1, the mix is the same bit for bit whatever plays in that group.
void a_game_without_one() {
    const Game without(false);
    const Game taken;

    taken.core().registry.set_ducker(0, {});

    for (const Game* const game : {&without, &taken}) {
        game->mute(kMessage);
        CHECK(game->stream(kMusic) != 0 && game->sound(0) != 0 && game->stream(kMessage) != 0);
        game->core().run(48'000);
    }

    CHECK(without.core().mix == taken.core().mix);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    down_and_back();
    the_lower_one_counts();
    set_and_taken_away();
    what_a_message_turns_down();
    who_turns_down();
    a_message_that_waits();
    in_a_hold();
    after_a_save_state();
    a_mods_sound();
    no_step_on_the_way();
    a_game_without_one();

    return test::result();
}
