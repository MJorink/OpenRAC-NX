// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// No clicks (the plan's chapter 10, "No clicks"): whatever ends, pauses or changes a sound or a recording, at whatever
// moment, the mix never jumps; while the start of a sound is as sharp as ever. A click is found as a step from one frame
// to the next that neither the sound itself nor a change of its loudness over 64 frames makes. The engine of before
// Taunter had one nearly every time (docs/taunter/PROGRESS.md); here the detector is shown a cut to find.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

#include "taunter/dsp/voice.h"
#include "taunter/formats/adpcm.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/stand_in_mixer.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::BankSound;

namespace {

// The recording's tone, low enough that a frame is nearly as loud as the last.
constexpr double kHertz = 100.0;
// Four octaves down, in 1/128 of a semitone: the banks' square wave then takes 448 frames, and each of its
// edges 16.
constexpr std::int32_t kLow = -4 * 12 * 128;
// Full volume, and the word for a sound's own pan.
constexpr std::int32_t kFull = 0x400;
constexpr std::int32_t kOwnPan = -1;

// The core with a bank.
class Game : public test::WholeCore {
public:
    // One whose samples are read with `filter`.
    explicit Game(Filter filter) : WholeCore(filter) {
        constexpr std::array<BankSound, 3> kSounds{
            BankSound{}, BankSound{.group = 3, .reverb = true}, BankSound{.group = 5}
        };

        file = test::sounds::make_bank(kSounds);
        bank = registry.add_bank(test::make_playable_bank(file));
    }

    // Plays sound `sound` of the bank, a low tone.
    std::uint32_t play(std::int32_t sound, std::int32_t volume = kFull) {
        return registry.play(bank, sound, {volume, kOwnPan, kLow, 0});
    }

    // Sets the player's volume of `bus`.
    void set_volume(Bus bus, float volume) { mixer.mixer().set_volume(bus, volume); }

    std::uint32_t bank = 0;          // The bank.
    std::vector<std::uint8_t> file;  // Its file.
};

// What a game does with something that sounds, in one step or several.
struct Event {
    std::string_view name;                               // For the report.
    std::function<void(Game&)> begin;                    // Has it sound.
    std::vector<std::function<void(Game&)>> steps = {};  // What is done then, some time apart.
};

// Returns the largest step from a frame to the next in `mix`, on either side.
float steepest(std::span<const float> mix) {
    float most = 0.0f;

    // Each number against its side's last.
    for (std::size_t n = 2; n < mix.size(); ++n) {
        most = std::max(most, std::abs(mix[n] - mix[n - 2]));
    }

    return most;
}

// Plays `event` at `count` moments with `filter`. Returns how many of its steps clicked.
int clicks_of(const Event& event, Filter filter, int count, std::uint32_t seed) {
    std::mt19937 random{seed};
    int clicks = 0;

    // Another moment each time.
    for (int n = 0; n < count; ++n) {
        const auto game = std::make_unique<Game>(filter);

        event.begin(*game);
        // Past its sharp start, and any time after it.
        game->run(2000 + random() % 2000);
        // The sound by itself.
        const std::size_t before = game->mix.size();

        game->run(4000);
        const std::span<const float> steady = std::span<const float>(game->mix).subspan(before);
        const float loudest = std::max(std::ranges::max(steady), -std::ranges::min(steady));
        // As much again for a loudness that goes all the way in 64 frames, and a tenth for the filter.
        const float allowed = 1.1f * (steepest(steady) + loudest / 64.0f);

        CHECK(loudest > 0.05f);

        // One step after the other.
        for (const std::function<void(Game&)>& step : event.steps) {
            const std::size_t from = game->mix.size() - 2;

            step(*game);
            game->run(600 + random() % 600);
            clicks += steepest(std::span<const float>(game->mix).subspan(from)) > allowed ? 1 : 0;
        }
    }

    return clicks;
}

// Returns every event of the plan's table, for sounds and for recordings.
std::vector<Event> every_event(std::uint32_t sector) {
    // A sound of the bank, one that feeds the reverb with it, and a recording.
    const auto sound = [](Game& game) {
        game.play(2);
    };
    const auto with_reverb = [](Game& game) {
        game.registry.set_reverb(4, 0x4000, 0, 0);
        game.play(1);
    };
    // The game's handles start afresh with each game, so each is the first.
    constexpr std::uint32_t kSound = 1;
    constexpr std::uint32_t kStream = kStreamTag | 1;
    const auto music = [sector](Game& game) {
        CHECK(
            game.recordings.play({.sector = sector, .volume = 0x300, .group = 1, .loop = true})
            == kStream
        );
    };
    const auto hold = [](Game& game) {
        game.held = true;
    };
    const auto go_on = [](Game& game) {
        game.held = false;
    };

    return {
        {"a voice is taken", sound, {[](Game& game) {
             // The first sound is the oldest, and gives way to the last of these, which are silent.
             for (int n = 0; n < 48; ++n) {
                 game.play(0, 0);
             }
         }}},
        {"all sounds are cut", sound, {[](Game& game) { game.registry.stop_all(); }}},
        {"a bank is unloaded", sound, {[](Game& game) { game.registry.unload_bank(game.bank); }}},
        {"a save state is loaded", with_reverb, {[](Game& game) {
             std::vector<std::uint8_t> state(kSnapshotBytes);

             CHECK(game.registry.save_snapshot(state));
             CHECK(game.registry.load_snapshot(state, test::make_playable_bank));
             game.recordings.start_afresh();
         }}},
        {"a sound's group is paused",
         sound,
         {[](Game& game) { game.registry.pause_groups(1u << 5); },
          [](Game& game) { game.registry.continue_groups(1u << 5); }}},
        {"a sound is held", with_reverb, {hold, go_on}},
        {"a sound's volume changes",
         sound,
         {[](Game& game) { game.registry.set_params(kSound, 1, {.volume = 0}); },
          [](Game& game) { game.registry.set_params(kSound, 1, {.volume = kFull}); }}},
        // All on one side to begin with: as loud there as it gets.
        {"a sound's pan changes",
         [sound](Game& game) {
             sound(game);
             game.registry.set_params(kSound, 6, {.pan = 90});
         },
         {[](Game& game) { game.registry.set_params(kSound, 6, {.pan = 270}); },
          [](Game& game) { game.registry.set_params(kSound, 6, {.pan = 0}); }}},
        {"a sound's group's volume changes",
         sound,
         {[](Game& game) { game.registry.set_group_volume(5, 0); },
          [](Game& game) { game.registry.set_group_volume(5, kFull); }}},
        {"the reverb is another",
         with_reverb,
         {[](Game& game) { game.registry.set_reverb(1, 0x4000, 0, 0); },
          [](Game& game) { game.registry.set_reverb(0, 0, 0, 0); }}},
        {"a recording is stopped", music, {[](Game& game) { game.recordings.stop(kStream); }}},
        {"a recording is paused",
         music,
         {[](Game& game) { game.recordings.pause(kStream, true); },
          [](Game& game) { game.recordings.pause(kStream, false); }}},
        {"a paused recording is stopped",
         music,
         {[](Game& game) { game.recordings.pause(kStream, true); },
          [](Game& game) { game.recordings.stop(kStream); }}},
        {"a recording's group is paused",
         music,
         {[](Game& game) { game.registry.pause_groups(1u << 1); },
          [](Game& game) { game.registry.continue_groups(1u << 1); }}},
        {"music is held",
         music,
         {[](Game& game) { game.recordings.hold_music(true); },
          [](Game& game) { game.recordings.hold_music(false); }}},
        {"a recording is held", music, {hold, go_on}},
        {"a held recording is stopped",
         music,
         {hold, [](Game& game) { game.recordings.stop(kStream); }, go_on}},
        {"the player's volume of the sounds changes",
         with_reverb,
         {[](Game& game) { game.set_volume(Bus::Effects, 0.0f); },
          [](Game& game) { game.set_volume(Bus::Effects, 1.0f); }}},
        {"the player's volume of the music changes",
         music,
         {[](Game& game) { game.set_volume(Bus::Music, 0.0f); },
          [](Game& game) { game.set_volume(Bus::Music, 1.0f); }}},
        {"a recording's volume changes",
         music,
         {[](Game& game) { game.recordings.set_volume(kStream, 0); },
          [](Game& game) { game.recordings.set_volume(kStream, kFull); }}},
        {"a recording's group's volume changes",
         music,
         {[](Game& game) { game.registry.set_group_volume(1, 0); },
          [](Game& game) { game.registry.set_group_volume(1, kFull); }}},
    };
}

// Checks that the detector finds a sound that is cut where it is loudest.
void a_cut_would_be_found() {
    const auto game = std::make_unique<Game>(Filter::Clean);

    game->play(2);
    game->run(2000);
    const std::size_t before = game->mix.size();

    game->run(4000);
    const std::span<float> steady = std::span(game->mix).subspan(before);
    const auto loudest = std::ranges::max_element(steady);
    const float allowed = 1.1f * (steepest(steady) + *loudest / 64.0f);

    std::ranges::fill(loudest + 1, steady.end(), 0.0f);
    CHECK(steepest(steady) > allowed);
}

// Checks each event at many moments.
void nothing_clicks(std::uint32_t sector) {
    // One after the other.
    for (const Event& event : every_event(sector)) {
        const int now = clicks_of(event, Filter::Clean, 40, 1);
        const int console = clicks_of(event, Filter::Original, 10, 2);

        // Which one it was.
        if (now + console > 0) {
            std::printf(
                "%s: %d of %zu steps clicked\n",
                std::string(event.name).c_str(),
                now + console,
                50 * event.steps.size()
            );
        }

        CHECK(now == 0 && console == 0);
    }
}

// Checks that a sound begins with its first frame at its full loudness, whatever else goes on: as a voice
// that nothing changes. So does a recording, also one that starts paused, or in a hold.
void a_start_is_not_softened(std::uint32_t sector, std::span<const std::int16_t> tone) {
    constexpr std::size_t kFrames = 1000;
    const Resampler clean(Filter::Clean);
    std::array<float, kFrames * 2> alone{};

    // The bank's sound on a voice by itself.
    {
        const auto game = std::make_unique<Game>(Filter::Clean);
        const auto cut = std::make_unique<Game>(Filter::Clean);
        const std::unique_ptr<LoadedBank> bank = test::make_playable_bank(game->file);
        const assets::Tone first = bank->contents().grains.front().tone();
        Voice voice;

        game->play(2);
        game->run(kFrames);
        voice.start(bank->sample(first), 1.0f / 16.0f, bank->envelope(first));
        const float level = std::ranges::max(game->mix);

        voice.set_gain({1.0f, 1.0f});
        voice.add_to(clean, alone);
        const float whole = std::ranges::max(alone);
        float most = 0.0f;

        // The loudness of the library's volumes, measured far from the start, is the only difference.
        for (std::size_t n = 0; n < alone.size(); ++n) {
            most = std::max(most, std::abs(game->mix[n] - alone[n] * level / whole));
        }

        CHECK(level > 0.05f && most < 1e-5f);

        // On the voice of another, silent one, and at the moment something else is cut.
        for (int n = 0; n < 48; ++n) {
            cut->play(0, 0);
        }

        cut->run(3000);
        const std::size_t from = cut->mix.size();

        cut->registry.stop_all();
        cut->play(2);
        cut->run(kFrames);
        CHECK(
            std::equal(
                game->mix.begin(),
                game->mix.end(),
                cut->mix.begin() + static_cast<std::ptrdiff_t>(from)
            )
        );
    }

    // The recording, three ways.
    for (int way = 0; way < 3; ++way) {
        const auto game = std::make_unique<Game>(Filter::Clean);
        const std::uint32_t stream = game->recordings.play(
            {.sector = sector, .volume = kFull, .group = 1, .paused = way == 1, .loop = true}
        );
        std::array<float, kFrames> direct{};
        double position = 0.0;
        float most = 0.0f;

        game->held = way == 2;

        // Nothing is heard until it may begin.
        if (way != 0) {
            game->run(kFrames);
            CHECK(std::ranges::all_of(game->mix, [](float sample) { return sample == 0.0f; }));
            game->mix.clear();
            game->recordings.pause(stream, false);
            game->held = false;
        }

        game->run(kFrames);
        clean.read(Sample(tone.first(kFrames * 2)), position, 1.0f, direct);

        for (std::size_t n = 0; n < kFrames; ++n) {
            most = std::max(most, std::abs(game->mix[n * 2] - direct[n]));
        }

        CHECK(most < 1e-6f);
    }
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    // A second in whole ADPCM frames, and whole waves of the tone: as a loop it has no seam.
    const std::vector<std::uint8_t> body =
        assets::encode_adpcm(test::sounds::sine(kHertz, 48'000, 47'040, 0.5), false);
    const std::uint32_t sector = test::put_vag(body, 48'000);

    a_cut_would_be_found();
    nothing_clicks(sector);
    a_start_is_not_softened(sector, assets::decode_adpcm(body));

    return test::result();
}
