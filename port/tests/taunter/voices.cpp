// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The one voice (taunter/dsp/): its envelope with the rates its fields mean on the console, its samples and their loops at
// any speed, both of random ones held by their numbers (record.h); noise; and that a voice that has ended lets go of its
// bank.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include "taunter/control/loaded_bank.h"
#include "taunter/dsp/envelope.h"
#include "taunter/dsp/sample.h"
#include "taunter/dsp/voice.h"
#include "taunter/mix/mixer.h"
#include "taunter/sequencer/sequencer.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/record.h"

using namespace openrac;
using namespace openrac::taunter;

namespace {

// Every group on one bus.
constexpr std::array<Bus, kVolumeGroups> kOneBus{};
const Resampler kClean(Filter::Clean);
const Resampler kOriginal(Filter::Original);

// Fastest attack, full sustain, held, fastest linear release.
constexpr std::uint16_t kAdsr1 = 0x000F;
constexpr std::uint16_t kAdsr2 = 0x1FC0;

// ---- The envelope ----

// Returns whether `a` is within `tolerance` of `b`.
bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}

// Checks the attack's length, the sustain's level, the exponential release and the end.
void envelopes_as_rates() {
    // A linear attack of shift 10, step 7 - 0: 7 * 2^1 = 14 steps of 32767 a frame, so full in about 2340 frames.
    Envelope envelope;

    envelope.start(read_envelope(10 << 10, kAdsr2));
    int frames = 0;

    for (; envelope.level() < 1.0f && frames < 100'000; ++frames) {
        envelope.advance();
    }

    CHECK(near(frames, 32767.0 / 14.0, 3.0));
    // The sustain's level is in the low four bits, in sixteenths.
    CHECK(near(read_envelope(0x0007, kAdsr2).sustain_level, (8 << 11) / 32767.0, 1e-6));
    CHECK(near(read_envelope(kAdsr1, kAdsr2).sustain_level, 1.0, 1e-6));

    // An exponential fall loses the same share every frame.
    Envelope released;

    released.start(read_envelope(kAdsr1, 0x1FC0 | 0x0020 | 12));

    for (int n = 0; n < 100; ++n) {
        released.advance();
    }

    released.release();
    const float a = released.level();

    released.advance();
    const float b = released.level();

    released.advance();
    CHECK(b < a && near(b / a, released.level() / b, 1e-4));

    // It is over once it is silent.
    for (int n = 0; n < 1'000'000 && !released.over(); ++n) {
        released.advance();
    }

    CHECK(released.over());
}

// Checks 4,000 random pairs of fields, each from its attack through a release to its end, by what they add up to.
void envelopes_as_they_were() {
    std::mt19937 random(1);
    test::Record record;
    int over = 0;

    for (int n = 0; n < 4000; ++n) {
        const auto adsr1 = static_cast<std::uint16_t>(random());
        const auto adsr2 = static_cast<std::uint16_t>(random());
        const int release_at = static_cast<int>(random() % 3000);
        std::vector<float> levels;
        Envelope envelope;

        envelope.start(read_envelope(adsr1, adsr2));

        // Long enough for the most of them to be over.
        for (int frame = 0; frame < 6000; ++frame) {
            if (frame == release_at) {
                envelope.release();
            }

            envelope.advance();
            levels.push_back(envelope.level());
        }

        over += envelope.over() ? 1 : 0;
        record.heard(levels);

        if (n % 1000 == 999) {
            record.said(over);
            record.part();
        }
    }

    CHECK(record.is(0x77D1'3516'7F74'3D33, {0.339614, 0.373244, 0.355905, 0.341255}));
}

// Returns `count` random frames.
std::vector<std::int16_t> noise(std::mt19937& random, std::size_t count) {
    std::vector<std::int16_t> frames(count);

    std::ranges::generate(frames, [&] { return static_cast<std::int16_t>(random()); });

    return frames;
}

// Checks 3,000 random tones: samples of 1 to 60 frames, half of them with a loop anywhere in them, at speeds from standing
// still to past the most there is, changed on the way, with each filter.
void voices_as_they_were() {
    std::mt19937 random(2);
    test::Record record;

    for (const Resampler& filter : {kClean, kOriginal}) {
        int ended = 0;

        for (int n = 0; n < 3000; ++n) {
            const std::vector<std::int16_t> frames = noise(random, 1 + random() % 60);
            const bool looped = random() % 2 == 0;
            const std::size_t loop_start = random() % frames.size();
            const Sample sample = looped ? Sample(frames, 1, loop_start) : Sample(frames);
            // A sustain that holds, or falls until it is over; releases of any kind.
            const auto adsr2 =
                static_cast<std::uint16_t>((random() % 2 == 0 ? 0x1FC0 : 0x4E40) | random() % 0x40);
            Voice voice;

            voice.start(
                &sample, static_cast<float>(random() % 5000) / 1000.0f, read_envelope(kAdsr1, adsr2)
            );

            // Ten blocks of any length, and something done before each.
            for (int block = 0; block < 10; ++block) {
                const float left = static_cast<float>(random() % 100) / 100.0f;
                const float right = static_cast<float>(random() % 100) / 100.0f;
                std::vector<float> out((1 + random() % 200) * 2);

                voice.set_gain({left, right});
                voice.set_speed(
                    random() % 4 == 0 ? 0.0f : static_cast<float>(random() % 5000) / 1000.0f
                );

                // Released half way.
                if (block == 5) {
                    voice.release();
                }

                voice.add_to(filter, out);
                record.heard(out);
                record.said(voice.active() ? 1 : 0);
            }

            ended += voice.active() ? 0 : 1;
        }

        // Some ended and some were still going.
        CHECK(ended > 500 && ended < 2900);
        record.part();
    }

    CHECK(record.is(0xD5E4'63BD'92D1'25A4, {0.069485, 0.070991}));
}

// ---- What a voice plays ----

// Returns the frames a sound of `sample` with the envelope kAdsr1 and `adsr2` plays at `speed`, five seconds at most.
int frames_played(const Sample& sample, float speed, std::uint16_t adsr2) {
    Voice voice;
    std::array<float, 2> out{};
    int frames = 0;

    voice.start(&sample, speed, read_envelope(kAdsr1, adsr2));

    for (; voice.active() && frames < 5 * 48'000; ++frames) {
        voice.add_to(kClean, out);
    }

    return frames;
}

// Checks how long a sound that plays once is at each speed, and that a looped one whose sustain falls ends once it is silent,
// linear or exponential, where one whose sustain holds, rises or falls at the slowest rate plays on.
void how_long_a_voice_plays() {
    std::mt19937 random(3);
    const Sample once(noise(random, 1120));
    const Sample looped(noise(random, 112), 1, 0);

    CHECK(near(frames_played(once, 1.0f, kAdsr2), 1120, 1.0));
    CHECK(near(frames_played(once, 2.0f, kAdsr2), 560, 1.0));
    // rac3's arena crowd: linear, shift 14, step -8 + 1, so 7 / 8 of a step a frame. The decay's one step has halved the
    // level before it: 16384 steps to fall.
    CHECK(near(frames_played(looped, 1.0f, 0x4E40), 16384.0 / 0.875, 30.0));
    // Exponential, shift 10, step -8: 16 / 32768 of the level a frame, from a half to 1 / 32768.
    CHECK(near(
        frames_played(looped, 1.0f, 0xCA00),
        std::log(16384.0) / -std::log(1.0 - 16.0 / 32768.0),
        60.0
    ));

    // Held at the slowest rate, rising or falling (the banks' usual loops), and rising fast.
    for (const int adsr2 : {0x1FC0, 0x5FC0, 0xDFC0, 0x0000}) {
        CHECK(frames_played(looped, 1.0f, static_cast<std::uint16_t>(adsr2)) == 5 * 48'000);
    }
}

// Checks a voice without a sample, or with an empty one: it has ended before it began.
void nothing_to_play() {
    const Sample empty(std::vector<std::int16_t>{});
    Voice voice;
    std::array<float, 8> out{};

    voice.start(nullptr, 1.0f, read_envelope(0x000F, 0x1FC0));
    CHECK(!voice.active());
    voice.start(&empty, 1.0f);
    CHECK(!voice.active());
    voice.set_gain({1.0f, 1.0f});
    voice.release();
    voice.add_to(kClean, out);
    CHECK(std::ranges::all_of(out, [](float sample) { return sample == 0.0f; }));
    CHECK(!Sample(std::vector<std::int16_t>{}, 1, 0).looped());
}

// Checks a stereo sample, each side its own, without an envelope: at its level from the first frame to
// the last, and what is sent on as heard.
void stereo_at_full_level() {
    // 100 frames of a quarter on the left and minus a half on the right.
    std::vector<std::int16_t> frames;

    for (int n = 0; n < 100; ++n) {
        frames.push_back(8192);
        frames.push_back(-16'384);
    }

    const Sample sample(frames, 2);
    Voice voice;
    std::vector<float> out(std::size_t{2} * 120, 1.0f);
    std::vector<float> send(out.size());

    CHECK(sample.size() == 100 && sample.channels() == 2);
    voice.start(&sample, 1.0f);
    voice.set_gain({1.0f, 0.5f});
    voice.add_to(kClean, out, send);
    // Added to what was there, and nothing after the end.
    CHECK(near(out[100], 1.25, 1e-3) && near(out[101], 0.75, 1e-3));
    // The filter's own swing at an edge is a tenth at most.
    CHECK(near(out[0], 1.25, 0.03) && near(out[198], 1.25, 0.03));
    CHECK(out[200] == 1.0f && out[201] == 1.0f && !voice.active());
    CHECK(near(send[100], 0.25, 1e-3) && near(send[101], -0.25, 1e-3) && send[200] == 0.0f);

    // Released, it is silent after one frame.
    voice.start(&sample, 1.0f);
    voice.set_gain({1.0f, 1.0f});
    voice.release();
    std::ranges::fill(out, 0.0f);
    voice.add_to(kClean, out);
    CHECK(near(out[0], 0.25, 0.03) && out[2] == 0.0f && !voice.active());
}

// Checks noise in place of a sample: it sounds on both sides as loud as it is told, and ends by its
// release.
void a_voice_of_noise() {
    Voice voice;
    std::vector<float> out(std::size_t{2} * 4800);
    std::vector<float> send(out.size());

    voice.start_noise(0.5f, read_envelope(0x00FF, 0x1FC0));
    CHECK(voice.active());
    voice.set_gain({1.0f, 0.5f});
    voice.add_to(kClean, out, send);
    int different = 0;
    float most = 0.0f;

    for (std::size_t n = 0; n < out.size(); n += 2) {
        different += out[n + 1] != out[n] * 0.5f || send[n] != out[n] ? 1 : 0;
        most = std::max(most, std::abs(out[n]));
    }

    CHECK(different == 0);
    CHECK(most > 0.5f && most <= 1.0f);
    voice.release();
    voice.add_to(kClean, out);
    CHECK(!voice.active());
    // The next one has a sample again, and one without is over at once.
    voice.start(nullptr, 1.0f);
    CHECK(!voice.active());
}

// ---- What a voice lets go of ----

// Mixes `frames` frames of `sequencer` on `mixer`, a script tick at a time.
void mix(Sequencer& sequencer, Mixer& mixer, std::size_t frames) {
    std::array<float, kMostFrames * 2> out{};

    // Ends with the last tick.
    for (std::size_t at = 0; at < frames;) {
        const std::size_t until_tick = sequencer.advance(frames - at, 0);

        mixer.mix(until_tick);
        mixer.sum(std::span(out).first(until_tick * 2));
        at += until_tick;
    }
}

// Checks where a tone for the reverb alone is heard: there, or nowhere without the flag that sends
// it. It holds its voice all the same.
void tones_for_the_reverb_alone() {
    // With the flag, and without.
    for (const bool sent : {true, false}) {
        const auto flags = static_cast<std::uint16_t>(
            assets::kToneReverbOnly | (sent ? assets::kToneToReverb : 0)
        );
        const std::vector<test::sounds::ScriptSound> sounds{
            {.grains = {test::sounds::tone_grain(
                 {.volume = 127,
                  .center_note = -60,
                  .adsr1 = 0x000F,
                  .adsr2 = 0x1FC0,
                  .flags = flags}
             )}}
        };
        LoadedBank bank(test::sounds::make_script_bank(sounds));
        EventQueue events;
        Mixer mixer{kOneBus, Resampler(Filter::Clean)};
        const auto sequencer = std::make_unique<Sequencer>(mixer, events);
        std::array<float, 400> out{};

        sequencer->act(PutBank{0, &bank}, 0);
        sequencer->act(PlaySound{1, 0, 0, {0x400, 0, 0, 0}}, 0);
        mixer.mix(200);
        CHECK(mixer.active(0));
        mixer.sum(out);
        CHECK(mixer.reverb_send().used() == sent);
        CHECK(std::ranges::all_of(out, [](float sample) { return sample == 0.0f; }));
        sequencer->act(StopAll{}, 0);
    }
}

// Checks each way a voice ends, by itself, by a release, by a cut: its bank is then unloaded and freed,
// and the voice asked, told and used again. The address sanitizer sees a look at the freed bank.
void an_ended_voice_lets_go_of_its_bank() {
    using test::sounds::BankSound;
    using test::sounds::Lasts;
    constexpr std::array<BankSound, 2> kSounds{BankSound{.lasts = Lasts::Once}, BankSound{}};
    const std::vector<std::uint8_t> file = test::sounds::make_bank(kSounds);
    EventQueue events;
    Mixer mixer;
    const auto sequencer = std::make_unique<Sequencer>(mixer, events);
    std::uint32_t handle = 0;

    // By itself; released; cut with its bank.
    for (int way = 0; way < 3; ++way) {
        auto bank = std::make_unique<LoadedBank>(file);

        sequencer->act(PutBank{0, bank.get()}, 0);
        sequencer->act(PlaySound{++handle, 0, way == 0 ? 0u : 1u, {0x400, 0, 0, 0}}, 0);
        CHECK(mixer.active(0));

        // Released, it takes a few frames to silence.
        if (way == 1) {
            sequencer->act(StopSound{handle}, 0);
        }

        // Longer than the sound that plays once; the looping one plays on.
        mix(*sequencer, mixer, way == 2 ? 400 : 8000);
        CHECK(mixer.active(0) == (way == 2));
        CHECK(sequencer->sounds() == (way == 2 ? 1u : 0u));
        // The mixer is done with the bank, and the game thread frees it.
        sequencer->act(PutBank{0, nullptr}, 0);
        bank.reset();
        // The voice is still there to be asked, told and mixed.
        CHECK(!mixer.active(0));
        mixer.set_gain(0, {1.0f, 1.0f});
        mixer.set_speed(0, 1.0f);
        mixer.release(0);
        mix(*sequencer, mixer, 400);
        mixer.cut(0);
        CHECK(!mixer.active(0));
    }

    // And used again, by another bank.
    LoadedBank other(file);

    sequencer->act(PutBank{0, &other}, 0);
    sequencer->act(PlaySound{++handle, 0, 1, {0x400, 0, 0, 0}}, 0);
    mix(*sequencer, mixer, 400);
    CHECK(mixer.active(0));
    sequencer->act(StopAll{}, 0);
    CHECK(!mixer.active(0));
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    envelopes_as_rates();
    envelopes_as_they_were();
    voices_as_they_were();
    how_long_a_voice_plays();
    nothing_to_play();
    stereo_at_full_level();
    a_voice_of_noise();
    tones_for_the_reverb_alone();
    an_ended_voice_lets_go_of_its_bank();

    return test::result();
}
