// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The filters (taunter/dsp/resampler.h): the plan's quality table, every way of Clean's sums against the
// plain one, Original against the console's documented formula in whole numbers, loops of any length
// without a seam, and speeds up to four times.

#include "taunter/dsp/resampler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include "taunter/dsp/console_weights.h"
#include "taunter/dsp/sample.h"
#include "taunter/dsp/voice.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::find_tone;
using test::sounds::HeardTone;
using test::sounds::kRate;
using test::sounds::sine;

namespace {

// Every way of doing Clean's sums.
constexpr std::array<Kernel, 4> kKernels{Kernel::Plain, Kernel::Sse2, Kernel::Avx2, Kernel::Neon};

// Returns `count` random numbers.
std::vector<std::int16_t> noise(std::mt19937& random, std::size_t count) {
    std::vector<std::int16_t> frames(count);

    std::ranges::generate(frames, [&] { return static_cast<std::int16_t>(random()); });

    return frames;
}

// Returns `frames` frames of `sample` from its start at `speed`, in its channels, silence after its end.
std::vector<float> read(
    const Resampler& resampler, const Sample& sample, float speed, std::size_t frames
) {
    const auto channels = static_cast<std::size_t>(sample.channels());
    std::vector<float> out(frames * channels);
    double position = 0.0;

    // A piece at a time, up to where a loop goes back.
    for (std::size_t at = 0; at < out.size();) {
        at += resampler.read(sample, position, speed, std::span(out).subspan(at)) * channels;

        // Its end.
        if (position >= resampler.end(sample)) {
            if (!sample.looped()) {
                break;
            }

            position = resampler.wrap(sample, position);
        }
    }

    return out;
}

// ---- The plan's table ----

// Returns the tone of `hertz` in a sample at `rate`, read with `resampler` for a second.
HeardTone tone(const Resampler& resampler, int rate, int hertz, double steps_a_frame) {
    const auto frames = static_cast<std::size_t>(rate);
    const Sample sample(sine(hertz, static_cast<std::uint32_t>(rate), frames * 2, 0.5));
    const float speed = static_cast<float>(rate) / static_cast<float>(kRate);
    const std::vector<float> all = read(resampler, sample, speed, kRate * 11 / 10);
    std::vector<float> mix;

    // The first tenth is the filter's beginning. Both sides, as a mix has them.
    for (std::size_t n = kRate / 10; n < all.size(); ++n) {
        mix.insert(mix.end(), {all[n], all[n]});
    }

    // The speed it is really read at: a float's, or a whole number of the filter's steps.
    const double real =
        steps_a_frame > 0.0 ? std::round(speed * steps_a_frame) / steps_a_frame : speed;

    return find_tone(mix, static_cast<double>(hertz) / rate * real * kRate);
}

// Checks each row of the plan's quality table (its chapter 10): Clean within 1 dB of its column or
// better, and Original as the console, whose column it gives, 6.2 dB down at 15 kHz.
void the_quality_table() {
    // A row: the sample's rate, the tone, Clean's number and the console's.
    struct Row {
        int rate;        // In hertz.
        int hertz;       // The tone.
        double clean;    // The tone against everything else, in dB.
        double console;  // The same on the console.
    };

    constexpr std::array<Row, 4> kRows{{
        {44'100, 5000, 92.7, 56.3},
        {44'100, 10'000, 82.2, 35.9},
        {44'100, 15'000, 71.2, 19.8},
        {22'050, 5000, 82.2, 35.9},
    }};
    const Resampler original(Filter::Original);

    // Row after row.
    for (const Row& row : kRows) {
        // Each way this processor has.
        for (const Kernel kernel : kKernels) {
            if (Resampler::has(kernel)) {
                const HeardTone heard =
                    tone(Resampler(Filter::Clean, kernel), row.rate, row.hertz, 0.0);

                CHECK(heard.over_rest_db >= row.clean - 1.0);
                // As loud as it went in.
                CHECK(std::abs(heard.level / 0.5 - 1.0) < 0.001);
            }
        }

        const double console = tone(original, row.rate, row.hertz, 4096.0).over_rest_db;

        CHECK(std::abs(console - row.console) < 0.2);
    }

    const double darker = tone(original, 44'100, 15'000, 4096.0).level / 0.5;

    CHECK(std::abs(20.0 * std::log10(darker) + 6.2) < 0.1);
}

// ---- The ways of the sums ----

// Checks each way against the plain one, on noise, in one channel and two, looped and not, at any speed:
// 120 dB below full scale at most, and as many frames.
void every_way_is_the_same() {
    // 120 dB down.
    constexpr float kMost = 1e-6f;
    const Resampler plain(Filter::Clean, Kernel::Plain);
    std::mt19937 random(1);
    int tested = 0;

    // The others.
    for (const Kernel kernel : kKernels) {
        if (!Resampler::has(kernel)) {
            continue;
        }

        const Resampler resampler(Filter::Clean, kernel);
        float most = 0.0f;

        // Any sample.
        for (int n = 0; n < 500; ++n) {
            const int channels = 1 + static_cast<int>(random() % 2);
            const std::size_t frames = 1 + random() % 300;
            const std::vector<std::int16_t> numbers =
                noise(random, frames * static_cast<std::size_t>(channels));
            const Sample sample = random() % 2 == 0 ? Sample(numbers, channels, random() % frames)
                                                    : Sample(numbers, channels);
            const float speed = static_cast<float>(1 + random() % 4000) / 1000.0f;
            const std::vector<float> was = read(plain, sample, speed, 400);
            const std::vector<float> is = read(resampler, sample, speed, 400);

            // Number by number.
            for (std::size_t i = 0; i < was.size(); ++i) {
                most = std::max(most, std::abs(was[i] - is[i]));
            }
        }

        CHECK(most < kMost);
        ++tested;
    }

    // The plain one and, on every processor the port runs on, another.
    CHECK(tested >= 2);
    CHECK(Resampler::best_kernel() != Kernel::Plain);
}

// ---- The console's filter ----

// Checks the table as its document describes it, and Original against the document's formula in whole
// numbers, at any speed: the same to the last bit.
void original_is_the_documents() {
    std::mt19937 random(2);
    const Resampler resampler(Filter::Original);
    bool sums = true;
    int different = 0;

    // "They do sum up to 7F7Fh..7F81h."
    for (std::size_t i = 0; i < 0x100; ++i) {
        const int sum = kConsoleWeights[i] + kConsoleWeights[0xFF - i] + kConsoleWeights[0x100 + i]
                        + kConsoleWeights[0x1FF - i];

        sums = sums && sum >= 0x7F7F && sum <= 0x7F81;
    }

    CHECK(sums);

    // Any sample, loud ones among them.
    for (int n = 0; n < 300; ++n) {
        const std::vector<std::int16_t> numbers = noise(random, 200);
        const Sample sample(numbers);
        const float speed = static_cast<float>(1 + random() % 4000) / 1000.0f;
        const auto pitch = static_cast<std::uint32_t>(std::lround(speed * 4096.0f));
        const std::vector<float> is = read(resampler, sample, speed, 300);
        // The console's counter: bit 12 and up is the frame, bits 4 to 11 the place after it.
        std::uint32_t counter = 0;
        const auto frame = [&](std::int64_t at) {
            return at >= 0 && at < std::ssize(numbers) ? numbers[static_cast<std::size_t>(at)] : 0;
        };

        // Frame by frame.
        for (const float value : is) {
            const auto older = static_cast<std::int64_t>(counter >> 12);
            const std::uint32_t i = (counter >> 4) & 0xFF;
            int out = 0;

            // To the sample's end, and silence after.
            if (older < std::ssize(numbers)) {
                out += (kConsoleWeights[0x0FF - i] * frame(older - 1)) >> 15;
                out += (kConsoleWeights[0x1FF - i] * frame(older)) >> 15;
                out += (kConsoleWeights[0x100 + i] * frame(older + 1)) >> 15;
                out += (kConsoleWeights[0x000 + i] * frame(older + 2)) >> 15;
            }

            different += value != static_cast<float>(out) / 32768.0f ? 1 : 0;
            counter += pitch;
        }
    }

    CHECK(different == 0);
}

// ---- Where a frame is heard ----

// Checks that a single loud frame comes out loudest at its own place, and as loud a step before it as a
// step after: a filter that is a frame off sounds as clean, and every sound would come early or late.
void a_frame_is_heard_at_its_place() {
    // The frame, among silent ones.
    constexpr std::size_t kAt = 50;
    std::vector<std::int16_t> frames(100, 0);

    frames[kAt] = 20'000;
    const Sample sample(frames);

    // Each way of each filter.
    for (const Filter filter : {Filter::Clean, Filter::Original}) {
        for (const Kernel kernel : kKernels) {
            // Not this processor's.
            if (!Resampler::has(kernel)) {
                continue;
            }

            // Four steps a frame.
            const std::vector<float> out = read(Resampler(filter, kernel), sample, 0.25f, 380);

            CHECK(std::ranges::max_element(out) - out.begin() == kAt * 4);
            // The console's table is half a step off its middle, 1/512 of a frame.
            CHECK(std::abs(out[kAt * 4 - 1] - out[kAt * 4 + 1]) < 0.002f);
        }
    }
}

// ---- Loops and speeds ----

// Checks what lies around a sample for the filter to read: silence before it and after one that ends, and
// after one that loops the loop, as often as it goes into the frames there are, from one frame on.
void the_tails_are_the_loop() {
    std::mt19937 random(5);
    int wrong = 0;

    // Each length of a loop up to twice the filter's, in one channel and two.
    for (std::size_t n = 0; n < 128; ++n) {
        const std::size_t channels = 1 + n / 64;
        const std::size_t loop = 1 + n % 64;
        const std::size_t before = random() % 40;
        const std::size_t size = before + loop;
        const std::vector<std::int16_t> numbers = noise(random, size * channels);
        const Sample ends(numbers, static_cast<int>(channels));
        const Sample loops(numbers, static_cast<int>(channels), before);

        CHECK(ends.size() == size && loops.size() == size && loops.loop_start() == before);

        // Every number there is, those before the first frame too.
        for (std::size_t i = 0; i < (kFramesBefore + size + kFramesAfter) * channels; ++i) {
            const auto at = static_cast<std::ptrdiff_t>(i)
                            - static_cast<std::ptrdiff_t>(kFramesBefore * channels);
            const std::size_t frame = i / channels - std::min(i / channels, kFramesBefore);
            const std::size_t side = i % channels;
            const bool inside = at >= 0 && frame < size;
            const std::size_t turned = frame < size ? frame : before + (frame - before) % loop;

            wrong += ends.data()[at] != (inside ? numbers[frame * channels + side] : 0) ? 1 : 0;
            wrong += loops.data()[at] != (at >= 0 ? numbers[turned * channels + side] : 0) ? 1 : 0;
        }
    }

    CHECK(wrong == 0);
}

// Checks loops of any length, from one frame on, against the same sound written out: no seam anywhere,
// where the loop goes back least of all.
void loops_have_no_seam() {
    std::mt19937 random(3);

    // The two filters the game is to have.
    for (const Filter filter : {Filter::Clean, Filter::Original}) {
        const Resampler resampler(filter);
        float most = 0.0f;

        // Most of them shorter than Clean's filter.
        for (int n = 0; n < 400; ++n) {
            const std::size_t loop = 1 + random() % (n % 4 == 0 ? 200 : 40);
            const std::size_t before = random() % 60;
            const std::vector<std::int16_t> numbers = noise(random, before + loop);
            std::vector<std::int16_t> written = numbers;
            const float speed = static_cast<float>(1 + random() % 4000) / 1000.0f;

            // For as long as it is read.
            while (written.size() < 1400) {
                written.push_back(written[written.size() - loop]);
            }

            const std::vector<float> was = read(resampler, Sample(written), speed, 330);
            const std::vector<float> is = read(resampler, Sample(numbers, 1, before), speed, 330);

            // Number by number.
            for (std::size_t i = 0; i < was.size(); ++i) {
                most = std::max(most, std::abs(was[i] - is[i]));
            }
        }

        // The place in a loop is worked out anew at each turn, which moves its last bits.
        CHECK(most < 1e-4f);
    }
}

// Checks what Clean does with tones too high for the output, at two and four times a sample's speed: at
// most a hundredth is left of one well above.
void high_tones_do_not_fold_back() {
    const Resampler clean(Filter::Clean);

    // A speed, and a tone that is then past half the output's rate.
    for (const auto& [speed, hertz] : {std::pair{2.0f, 16'000}, {2.0f, 20'000}, {4.0f, 14'000}}) {
        const Sample sample(sine(hertz, kRate, std::size_t{kRate} * 2, 0.5));
        const auto loudest = [&](const Resampler& resampler) {
            const std::vector<float> all = read(resampler, sample, speed, 20'000);
            float most = 0.0f;

            // Past the filter's beginning.
            for (const float value : std::span(all).subspan(100)) {
                most = std::max(most, std::abs(value));
            }

            return most;
        };

        CHECK(loudest(clean) < 0.005f);
    }
}

// Checks the ends of what there is to read: the shortest samples, at the slowest and the fastest speed,
// give no more than they have and stay within what a filter may add.
void the_shortest_samples() {
    std::mt19937 random(4);

    // Each filter.
    for (const Filter filter : {Filter::Clean, Filter::Original}) {
        const Resampler resampler(filter);
        bool within = true;

        for (int n = 0; n < 2000; ++n) {
            const std::size_t frames = 1 + random() % 5;
            const std::vector<std::int16_t> numbers = noise(random, frames);
            const float speed = n % 3 == 0 ? 4.0f : (n % 3 == 1 ? 0.01f : 1.0f);
            const Sample sample(numbers);
            std::vector<float> out(700, 9.0f);
            double position = 0.0;
            const std::size_t count = resampler.read(sample, position, speed, out);

            within = within && count >= 1 && count <= out.size();
            within = within && (count == out.size() || position >= static_cast<double>(frames));
            within = within && std::ranges::all_of(std::span(out).first(count), [](float value) {
                         return std::abs(value) < 2.0f;
                     });
            within = within && (count == out.size() || out[count] == 9.0f);
        }

        CHECK(within);
    }
}

// Checks that a voice ends where its length and its speed say, whatever the filter: the game asks whether a sound still
// plays, and the filter may not change the answer. Original counts its speed in 1/4096.
void the_filter_does_not_change_when_a_sound_ends() {
    std::mt19937 random(5);
    int different = 0;

    // Sounds that play once.
    for (int n = 0; n < 500; ++n) {
        const Sample sample(noise(random, 1 + random() % 2000));

        for (const Filter filter : {Filter::Clean, Filter::Original}) {
            const Resampler resampler(filter);
            const float speed = static_cast<float>(1 + random() % 16'000) / 4096.0f;
            Voice voice;
            int frames = 0;

            voice.start(&sample, speed);

            // Frame by frame.
            while (voice.active()) {
                std::array<float, 2> frame{};

                voice.add_to(resampler, frame);
                ++frames;
            }

            different +=
                frames != static_cast<int>(std::ceil(static_cast<double>(sample.size()) / speed))
                    ? 1
                    : 0;
        }
    }

    CHECK(different == 0);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    the_quality_table();
    every_way_is_the_same();
    original_is_the_documents();
    a_frame_is_heard_at_its_place();
    the_tails_are_the_loop();
    loops_have_no_seam();
    high_tones_do_not_fold_back();
    the_shortest_samples();
    the_filter_does_not_change_when_a_sound_ends();

    return test::result();
}
