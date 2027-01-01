// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How loud each version of the console's sound library plays (taunter/sequencer/library_rules.h): recordings beside
// the bank's sounds, whatever the game does to them meanwhile, and those by their pan.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <span>
#include <vector>

#include "taunter/dsp/envelope.h"
#include "taunter/sequencer/library_rules.h"
#include "taunter/spatial/layout.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::WholeCore;
using test::sounds::BankSound;

namespace {

// Returns what an envelope with the fields `adsr1` and `adsr2` leaves of a sound a second after its start.
float left_after_a_second(std::uint16_t adsr1, std::uint16_t adsr2) {
    Envelope envelope;

    envelope.start(read_envelope(adsr1, adsr2));

    for (int n = 0; n < 48'000; ++n) {
        envelope.advance();
    }

    return envelope.level();
}

// Checks that the rules' number is what the fields the libraries start a recording with come to.
void the_envelopes() {
    constexpr float kNear = 1e-4f;

    CHECK(std::abs(left_after_a_second(0x000F, 0x1FC0) - kRecordingEnvelope) < kNear);
    CHECK(std::abs(left_after_a_second(0x080F, 0x1FC0) - kRecordingEnvelope) < kNear);
    CHECK(left_after_a_second(0x88FF, 0x9FC6) > 0.99f);

    CHECK(rules_of(LibraryVersion::First).recording == kRecordingEnvelope);
    CHECK(rules_of(LibraryVersion::Second).recording == kRecordingEnvelope);
    CHECK(rules_of(LibraryVersion::Third).recording == 1.0f);
    CHECK(rules_of(LibraryVersion::Unknown).recording == 1.0f);

    // A movie of the library's, and one that another driver plays.
    CHECK(movie_gain({.library = LibraryVersion::Third}) == kRecordingEnvelope);
    CHECK(movie_gain({.library = LibraryVersion::Third, .library_movies = false}) == 1.0f);
}

// Mixes a passage with a core that has the library `version`: a recording that is turned
// down by the game step by step, with its group, by the port, paused, and followed by another.
std::vector<float> recordings_of(LibraryVersion version, std::uint32_t sector, bool stereo) {
    const auto core = std::make_unique<WholeCore>(
        Filter::Clean, true, kUsualBuses, &test::made_up_time, GameSound{.library = version}
    );
    const std::uint32_t left = stereo ? sector : 0;
    const std::uint32_t stream = core->recordings.play(
        {.sector = sector, .left_sector = left, .volume = 0x400, .group = 1, .one_voice = !stereo}
    );

    core->run(4'800);

    // The game's own fade, a step a tick.
    for (int volume = 0x400; volume > 0x100; volume -= 0x20) {
        core->recordings.set_volume(stream, volume);
        core->run(800);
    }

    core->registry.set_group_volume(1, 0x2CC);
    core->run(2'400);
    core->recordings.set_group_gain(1, 0.4f);
    core->run(4'800);
    core->recordings.pause(stream, true);
    core->run(1'200);
    core->recordings.pause(stream, false);
    core->recordings.play(
        {.sector = sector, .left_sector = left, .volume = 0x400, .group = 1, .queue_on = stream}
    );
    core->run(96'000);

    return core->mix;
}

// Checks that a recording is the same sound as without rules but for one gain, through all of that.
void recordings_keep_their_shape(std::uint32_t sector) {
    for (const bool stereo : {false, true}) {
        const std::vector<float> plain = recordings_of(LibraryVersion::Unknown, sector, stereo);

        CHECK(*std::ranges::max_element(plain) > 0.3f);

        for (const LibraryVersion version :
             {LibraryVersion::First, LibraryVersion::Second, LibraryVersion::Third}) {
            const std::vector<float> heard = recordings_of(version, sector, stereo);
            // A mono one is on one voice here.
            const float gain =
                rules_of(version).recording * (stereo ? 1.0f : rules_of(version).one_voice);
            float furthest = 0.0f;

            for (std::size_t n = 0; n < heard.size(); ++n) {
                furthest = std::max(furthest, std::abs(heard[n] - plain[n] * gain));
            }

            CHECK(heard.size() == plain.size() && furthest < 1e-6f);
        }
    }
}

// Returns a second of the sound of a bank at `pan` for `layout`, with the library `version`.
std::vector<float> sound_of(
    LibraryVersion version, std::int32_t pan, Layout layout = Layout::Stereo
) {
    constexpr std::array<BankSound, 1> kSound{};
    constexpr std::size_t kBlock = 480;
    const auto core = std::make_unique<WholeCore>(
        Filter::Clean, true, kUsualBuses, &test::made_up_time, GameSound{.library = version}
    );
    const std::uint32_t bank =
        core->registry.add_bank(test::make_playable_bank(test::sounds::make_bank(kSound)));
    const std::size_t others = channels_of(layout) - 2;
    std::vector<float> mix;
    std::vector<float> front(kBlock * 2);
    std::vector<float> around(kBlock * others);

    core->registry.play(bank, 0, {0x300, pan, 0, 0});

    for (int n = 0; n < 100; ++n) {
        static_cast<Renderer&>(core->mixer).render(front, false, layout, around);
        mix.insert(mix.end(), front.begin(), front.end());
        mix.insert(mix.end(), around.begin(), around.end());
    }

    return mix;
}

// Returns how loud `mix` is in all, every channel together.
double power(std::span<const float> mix) {
    double sum = 0.0;

    for (const float sample : mix) {
        sum += double{sample} * sample;
    }

    return std::sqrt(sum);
}

// Checks that a mono recording on one voice loses what a sound in the middle loses, and one on two voices nothing.
void one_voice_in_the_middle(std::uint32_t sector) {
    const auto loudest = [sector](LibraryVersion version, bool one_voice) {
        const auto core = std::make_unique<WholeCore>(
            Filter::Clean, true, kUsualBuses, &test::made_up_time, GameSound{.library = version}
        );

        core->recordings.play(
            {.sector = sector, .volume = 0x400, .group = 2, .one_voice = one_voice}
        );
        core->run(9'600);

        return *std::ranges::max_element(core->mix);
    };

    for (const LibraryVersion version :
         {LibraryVersion::First, LibraryVersion::Second, LibraryVersion::Third}) {
        // Each side of a sound in the middle against one side of a sound there.
        const double middle = power(sound_of(version, 0)) / std::numbers::sqrt2;
        const double pan = middle / power(sound_of(version, 90));

        CHECK(std::abs(loudest(version, true) / loudest(version, false) / pan - 1.0) < 1e-3);
    }
}

// Checks that a movie is as loud as its version's rule has it.
void movies() {
    const std::vector<std::int16_t> pushed(9'600, 16'384);

    for (const LibraryVersion version :
         {LibraryVersion::Unknown,
          LibraryVersion::First,
          LibraryVersion::Second,
          LibraryVersion::Third}) {
        const auto core = std::make_unique<WholeCore>(
            Filter::Clean, true, kUsualBuses, &test::made_up_time, GameSound{.library = version}
        );
        const float expected =
            version == LibraryVersion::Unknown ? 0.5f : 0.5f * kRecordingEnvelope;

        CHECK(core->mixer.movie().push(pushed) == pushed.size() / 2);
        core->run(480);
        CHECK(std::ranges::all_of(core->mix, [expected](float sample) {
            return std::abs(sample - expected) < 1e-6f;
        }));
    }
}

// Checks where the bank's sounds are loud: in the first version as before, in the later ones 3.01 dB louder in the
// middle and as they were at a side, with the same power everywhere; and that in no layout it is added twice.
void sounds_by_their_pan() {
    constexpr double kMiddle = std::numbers::sqrt2;
    constexpr double kNear = 1e-3;

    for (const std::int32_t pan : {0, 30, 90, 150, 200, 270}) {
        CHECK(sound_of(LibraryVersion::First, pan) == sound_of(LibraryVersion::Unknown, pan));
        const double third = power(sound_of(LibraryVersion::Third, 90));

        CHECK(std::abs(power(sound_of(LibraryVersion::Third, pan)) / third - 1.0) < kNear);

        // The same on both sides together, wherever it is.
        const double side = power(sound_of(LibraryVersion::Second, 90));

        CHECK(std::abs(power(sound_of(LibraryVersion::Second, pan)) / side - 1.0) < kNear);
    }

    for (const Layout layout :
         {Layout::Stereo, Layout::Headphones, Layout::Surround51, Layout::Surround71}) {
        const auto louder = [layout](std::int32_t pan) {
            return power(sound_of(LibraryVersion::Second, pan, layout))
                   / power(sound_of(LibraryVersion::First, pan, layout));
        };

        CHECK(std::abs(louder(0) / kMiddle - 1.0) < kNear);
        CHECK(std::abs(louder(180) / kMiddle - 1.0) < kNear);
        CHECK(std::abs(louder(90) - 1.0) < kNear);
        CHECK(std::abs(louder(270) - 1.0) < kNear);
    }
}

// Checks that the volume a game gives its movies is squared, as the library does.
void movies_in_a_group() {
    const std::vector<std::int16_t> pushed(9'600, 16'384);
    const auto core = std::make_unique<WholeCore>(
        Filter::Clean,
        true,
        kUsualBuses,
        &test::made_up_time,
        GameSound{.library = LibraryVersion::First, .movie_volume = 0x200}
    );

    CHECK(core->mixer.movie().push(pushed) == pushed.size() / 2);
    core->run(480);
    CHECK(std::ranges::all_of(core->mix, [](float sample) {
        return std::abs(sample - 0.125f * kRecordingEnvelope) < 1e-6f;
    }));
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    // A second of a tone with whole waves in it.
    const std::uint32_t sector = test::put_vag(
        assets::encode_adpcm(test::sounds::sine(450.0, 44'100, 44'100, 0.4), false), 44'100
    );

    the_envelopes();
    recordings_keep_their_shape(sector);
    one_voice_in_the_middle(sector);
    movies();
    movies_in_a_group();
    sounds_by_their_pan();

    return test::result();
}
