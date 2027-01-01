// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The filters (resampler.h), and Clean's weights.

#include "taunter/dsp/resampler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

#include "taunter/dsp/console_weights.h"

namespace openrac::taunter {
namespace {

static_assert(kFramesBefore >= static_cast<std::size_t>(sinc::kBefore));
// A loop is read on for as many frames as the filter reads backwards, and the filter reads on from there.
static_assert(kFramesAfter >= static_cast<std::size_t>(sinc::kTaps - 1));

// ---- Clean's weights ----

// The steps between two frames that have weights of their own.
constexpr int kSteps = 256;
// How softly the window ends (Kaiser's beta), and the highest tone kept as a share of the highest a sample
// has. Together they add less to a tone than its rounding to 16 bits did. They take 0.1 dB of a tone of
// 18 kHz in a sample at 44.1 kHz, and 0.7 dB of one of 19 kHz. START VALUES.
constexpr double kWindow = 10.0;
constexpr double kKept = 0.95;
// The cut-offs there are: from that one down by two octaves, eight to an octave.
constexpr int kCuts = 17;
constexpr int kCutsAnOctave = 8;
// The weights of one cut-off: a row a step, and one more for the frame after.
constexpr std::size_t kCutSize = std::size_t{kSteps + 1} * sinc::kTaps;

// Returns the modified Bessel function of the first kind and order 0, by its series.
double bessel(double x) {
    double term = 1.0;
    double sum = 1.0;

    // Ends where a term no longer counts.
    for (int n = 1; term > sum * 1e-17; ++n) {
        term *= (x / (2.0 * n)) * (x / (2.0 * n));
        sum += term;
    }

    return sum;
}

}  // namespace

// Clean's weights, worked out once.
class CleanWeights {
public:
    CleanWeights() : m_weights(kCutSize * kCuts) {
        std::vector<double> window(kCutSize);
        std::vector<double> row(static_cast<std::size_t>(sinc::kTaps));

        // The same for every cut-off.
        for (std::size_t n = 0; n < window.size(); ++n) {
            const double part = std::min(std::abs(place(n)) / (sinc::kTaps / 2.0), 1.0);

            window[n] = bessel(kWindow * std::sqrt(1.0 - part * part)) / bessel(kWindow);
        }

        // Each cut-off: all of the sample's tones up to a speed of 1, then fewer as it rises.
        for (int cut = 0; cut < kCuts; ++cut) {
            const double kept = kKept * std::exp2(-static_cast<double>(cut) / kCutsAnOctave);

            // Up to the middle between this one's speed and the next.
            m_speeds[static_cast<std::size_t>(cut)] =
                static_cast<float>(std::exp2((cut + 0.5) / kCutsAnOctave));

            // Each row's weights add up to 1, so that the loudness does not depend on the step.
            for (std::size_t at = 0; at < kCutSize; at += row.size()) {
                double sum = 0.0;

                for (std::size_t n = 0; n < row.size(); ++n) {
                    const double angle = std::numbers::pi * kept * place(at + n);

                    row[n] = (angle == 0.0 ? 1.0 : std::sin(angle) / angle) * window[at + n];
                    sum += row[n];
                }

                for (std::size_t n = 0; n < row.size(); ++n) {
                    m_weights[static_cast<std::size_t>(cut) * kCutSize + at + n] =
                        static_cast<float>(row[n] / sum);
                }
            }
        }
    }

    // Returns the weights for `speed`, row after row.
    [[nodiscard]] const float* at_speed(float speed) const noexcept {
        std::size_t cut = 0;

        // The nearest; the last one for all past it.
        while (cut + 1 < m_speeds.size() && speed > m_speeds[cut]) {
            ++cut;
        }

        return m_weights.data() + cut * kCutSize;
    }

private:
    // Returns how far weight `n` of a cut-off is from the place that is read, in frames.
    static double place(std::size_t n) {
        const auto step = static_cast<double>(n / sinc::kTaps);
        const auto tap = static_cast<double>(n % sinc::kTaps);

        return tap - static_cast<double>(sinc::kBefore) - step / kSteps;
    }

    std::vector<float> m_weights;         // By cut-off, step and frame.
    std::array<float, kCuts> m_speeds{};  // The highest speed each cut-off is for.
};

namespace {

// Returns the program's, made at the first call. Not for the mixer thread, which has them from its Resampler: on Windows
// each thread's first call locks, though they have long been made.
const CleanWeights& clean_weights() {
    static const CleanWeights kWeights;

    return kWeights;
}

// ---- The console's filter ----

// Returns the value at step `step` of 256 between the frame at `at` and the next, as the console has it:
// each frame's part cut to a whole number on its own.
float console(const std::int16_t* at, std::ptrdiff_t channels, std::size_t step) noexcept {
    const auto part = [&](std::ptrdiff_t n, std::size_t weight) {
        return (std::int32_t{kConsoleWeights[weight]} * at[n * channels]) >> 15;
    };

    return static_cast<float>(
               part(-1, 0xFF - step) + part(0, 0x1FF - step) + part(1, 0x100 + step) + part(2, step)
           )
           * sinc::kScale;
}

}  // namespace

// ---- What this processor has ----

bool Resampler::has(Kernel kernel) noexcept {
    // Each kind.
    switch (kernel) {
        case Kernel::Plain:
            return true;
        case Kernel::Sse2:
            return sinc::sse2().mono != nullptr;
        case Kernel::Avx2:
            return sinc::avx2().mono != nullptr && sinc::has_avx2();
        case Kernel::Neon:
            return sinc::neon().mono != nullptr;
    }

    return false;
}

Kernel Resampler::best_kernel() noexcept {
    // The widest first.
    for (const Kernel kernel : {Kernel::Avx2, Kernel::Sse2, Kernel::Neon}) {
        // It has it.
        if (has(kernel)) {
            return kernel;
        }
    }

    return Kernel::Plain;
}

Resampler::Resampler(Filter filter, Kernel kernel) : m_filter(filter) {
    // Each filter's own.
    switch (filter) {
        case Filter::Clean:
            m_weights = &clean_weights();
            m_lead = static_cast<double>(sinc::kBefore);
            break;
        case Filter::Original:
            m_lead = 1.0;
            break;
    }

    // The way of the sums.
    switch (kernel) {
        case Kernel::Plain:
            m_sums = sinc::plain();
            break;
        case Kernel::Sse2:
            m_sums = sinc::sse2();
            break;
        case Kernel::Avx2:
            m_sums = sinc::avx2();
            break;
        case Kernel::Neon:
            m_sums = sinc::neon();
            break;
    }
}

// ---- Reading ----

double Resampler::end(const Sample& sample) const noexcept {
    const auto size = static_cast<double>(sample.size());

    return sample.looped() ? size + m_lead : size;
}

double Resampler::wrap(const Sample& sample, double position) const noexcept {
    const auto size = static_cast<double>(sample.size());
    const auto loop = static_cast<double>(sample.loop_start());

    // Back by as much as it went past, more than once round where the loop is short.
    return loop + m_lead + std::fmod(position - (size + m_lead), std::max(size - loop, 1.0));
}

std::size_t Resampler::read(
    const Sample& sample, double& position, float speed, std::span<float> out
) const noexcept {
    const auto step = static_cast<double>(speed);

    return read_source(
        {.frames = sample.data(), .channels = sample.channels(), .end = end(sample)},
        position,
        // The console counts the place in 1/4096 of a frame, and so its speed.
        m_filter == Filter::Original ? std::round(step * 4096.0) / 4096.0 : step,
        out
    );
}

void Resampler::read_piece(
    const std::int16_t* frames, int channels, double& position, double speed, std::span<float> out
) const noexcept {
    // Whoever asks knows that it is not over.
    read_source(
        {.frames = frames, .channels = channels, .end = std::numeric_limits<double>::max()},
        position,
        speed,
        out
    );
}

std::size_t Resampler::read_source(
    const Source& source, double& position, double step, std::span<float> out
) const noexcept {
    // One of the two.
    switch (m_filter) {
        case Filter::Clean:
            return read_clean(source, position, step, out);
        case Filter::Original:
            return read_original(source, position, step, out);
    }

    return 0;
}

std::size_t Resampler::read_clean(
    const Source& source, double& position, double step, std::span<float> out
) const noexcept {
    // So many places at a time.
    constexpr std::size_t kPoints = 32;
    std::array<sinc::Point, kPoints> points;
    const auto channels = static_cast<std::size_t>(source.channels);
    const std::size_t frames = out.size() / channels;
    const sinc::Sum sums = channels == 1 ? m_sums.mono : m_sums.stereo;
    const float* const weights = m_weights->at_speed(static_cast<float>(step));
    std::size_t done = 0;

    // To the end of `out` or of the sample.
    while (done < frames && position < source.end) {
        std::size_t count = 0;

        // Where they are.
        for (; count < std::min(kPoints, frames - done) && position < source.end; ++count) {
            const auto frame = static_cast<std::ptrdiff_t>(position);
            const double steps = (position - static_cast<double>(frame)) * kSteps;
            const auto row = static_cast<int>(steps);

            points[count] = {
                .first = source.frames + (frame - sinc::kBefore) * source.channels,
                .weights = weights + row * sinc::kTaps,
                .between = static_cast<float>(steps - row),
            };
            position += step;
        }

        sums(points.data(), count, &out[done * channels]);
        done += count;
    }

    return done;
}

template <typename Value>
std::size_t Resampler::read_each(
    const Source& source, double& position, double step, std::span<float> out, const Value& value
) noexcept {
    const std::ptrdiff_t channels = source.channels;
    std::size_t at = 0;

    // To the end of `out` or of the sample.
    for (; at + static_cast<std::size_t>(channels) <= out.size() && position < source.end;
         position += step) {
        const auto frame = static_cast<std::ptrdiff_t>(position);
        const double past = position - static_cast<double>(frame);

        // Each side.
        for (std::ptrdiff_t side = 0; side < channels; ++side) {
            out[at++] = value(source.frames + frame * channels + side, channels, past);
        }
    }

    return at / static_cast<std::size_t>(channels);
}

std::size_t Resampler::read_original(
    const Source& source, double& position, double step, std::span<float> out
) noexcept {
    return read_each(
        source,
        position,
        step,
        out,
        [](const std::int16_t* at, std::ptrdiff_t channels, double past) {
            // Of the console's twelve bits the upper eight.
            return console(at, channels, static_cast<std::size_t>(past * 256.0));
        }
    );
}

}  // namespace openrac::taunter
