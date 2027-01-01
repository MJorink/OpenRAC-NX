// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads a sample at any speed: between its frames, and past the frames of a faster one. Two filters
// (the plan's chapter 10):
//
// - Clean, for recordings and the port's sounds: a windowed sinc over 32 frames. What it adds to a
//   tone is about what 16 bits add. Faster than the output's rate it lets fewer high tones through, so
//   that they do not come back as others.
// - Original, for the game's sounds: the console's own four frames and table (console_weights.h), in
//   its whole numbers and at its 1/4096 steps of speed. Darker below half a sample's rate. Above it, it
//   adds treble that is not in the sample; sounds of 8 to 16 kHz are muffled without it. As on the
//   console nothing is done against tones too high.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/dsp/sample.h"
#include "taunter/dsp/sinc.h"

namespace openrac::taunter {

// The filters.
enum class Filter : std::uint8_t {
    Clean,
    Original,
};

// How Clean's sums are done: all to the same result but for the last bits.
enum class Kernel : std::uint8_t {
    Plain,  // One number at a time; what the others are held to.
    Sse2,   // Four, on every 64-bit Intel or AMD processor.
    Avx2,   // Eight, on those with AVX2 and FMA.
    Neon,   // Four, on every 64-bit Arm processor.
};

// Clean's weights (resampler.cpp).
class CleanWeights;

// Reads samples with one filter. A value type. Made on any thread but the mixer's, since the first Clean
// one works out its weights; reading neither locks, waits, allocates nor frees.
class Resampler {
public:
    // Reads with `filter`, the best way this processor has.
    explicit Resampler(Filter filter) : Resampler(filter, best_kernel()) {}

    // The same in the way `kernel`, which this processor has to have; for tests and measurements.
    Resampler(Filter filter, Kernel kernel);

    // Returns the filter.
    [[nodiscard]] Filter filter() const noexcept { return m_filter; }

    // Returns whether this processor has `kernel`.
    static bool has(Kernel kernel) noexcept;
    // Returns the fastest it has.
    static Kernel best_kernel() noexcept;

    // Returns the place in `sample`, in its frames, at which it is over, or goes back into its loop: past
    // the end of a loop by as many frames as the filter reads backwards, which are then the loop's.
    [[nodiscard]] double end(const Sample& sample) const noexcept;
    // Returns where in its loop a looped `sample` goes on from `position`, which is at end() or past it.
    [[nodiscard]] double wrap(const Sample& sample, double position) const noexcept;

    // Writes the frames of `sample` from `position` on to `out`, in the sample's channels, each `speed`
    // (above 0, to 4) of its frames after the last, and moves `position` on. Stops when that comes to
    // end(). `position` is below it, and `out` has room for a frame or more. Returns the frames written.
    std::size_t read(
        const Sample& sample, double& position, float speed, std::span<float> out
    ) const noexcept;

    // The same for a piece of a longer sound: `frames` points to its frame 0, in `channels` channels, and
    // around every place that is read there are as many frames as a Sample has at its ends. Fills `out`.
    // The step is taken as it is by Original too: how far a recording comes is what the game is told.
    void read_piece(
        const std::int16_t* frames,
        int channels,
        double& position,
        double speed,
        std::span<float> out
    ) const noexcept;

private:
    // What is read.
    struct Source {
        const std::int16_t* frames = nullptr;  // Its frame 0.
        std::ptrdiff_t channels = 1;           // 1 or 2.
        double end = 0.0;                      // Where it is over.
    };

    // The two filters. Each goes on by `step` frames.
    std::size_t read_source(
        const Source& source, double& position, double step, std::span<float> out
    ) const noexcept;
    std::size_t read_clean(
        const Source& source, double& position, double step, std::span<float> out
    ) const noexcept;
    // Goes through the places one by one, for the one after this: `value` gives the number at one.
    template <typename Value>
    static std::size_t read_each(
        const Source& source,
        double& position,
        double step,
        std::span<float> out,
        const Value& value
    ) noexcept;
    static std::size_t read_original(
        const Source& source, double& position, double step, std::span<float> out
    ) noexcept;

    Filter m_filter;                          // Which.
    sinc::Sums m_sums;                        // Clean's.
    const CleanWeights* m_weights = nullptr;  // The program's, for Clean.
    double m_lead = 0.0;                      // The frames it reads backwards of a loop.
};

}  // namespace openrac::taunter
