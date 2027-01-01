// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The Clean filter's sum, for resampler.cpp alone: 32 frames of a sample times 32 weights, in plain C++
// and for the processors that take several at a time. The plain one is what the others are held to.

#pragma once

#include <cstddef>
#include <cstdint>

namespace openrac::taunter::sinc {

// The frames a sum is over: 15 before the one it is at, that one, and 16 after it.
inline constexpr std::ptrdiff_t kTaps = 32;
inline constexpr std::ptrdiff_t kBefore = 15;
// A sample's numbers as shares of full scale.
inline constexpr float kScale = 1.0f / 32768.0f;

// One place to read a sample at.
struct Point {
    const std::int16_t* first = nullptr;  // The first of the 32 frames.
    const float* weights = nullptr;  // The weights of the step before the place; the next's follow.
    float between = 0.0f;            // How far it is from the one step to the next, 0 to below 1.
};

// Works out `count` points of a sample in 1 or 2 channels and writes them to `out`, as many numbers a
// point as there are channels.
using Sum = void (*)(const Point* points, std::size_t count, float* out) noexcept;

// The sums of one kind of processor.
struct Sums {
    Sum mono = nullptr;    // For 1 channel.
    Sum stereo = nullptr;  // For 2, interleaved.
};

// Each kind's. Null where this program is for another processor; to be called only where it has them.
Sums plain() noexcept;
Sums sse2() noexcept;
Sums avx2() noexcept;
Sums neon() noexcept;

// Returns whether the processor this runs on has AVX2 and FMA, and the system keeps their registers.
bool has_avx2() noexcept;

}  // namespace openrac::taunter::sinc
