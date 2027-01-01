// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How the audio threads' processor counts. A sound that dies away ends in numbers so small that a
// processor counts with them many times slower, and that nobody hears: they are taken as 0. And it
// rounds to nearest, whoever made the thread: on Linux a thread begins with its maker's mode, and
// the game's thread rounds towards 0 as the console does (runtime/ee.cpp).

#pragma once

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <xmmintrin.h>
#define OPENRAC_TAUNTER_SSE 1
#endif

namespace openrac::taunter {

// Has its thread take numbers below 2^-126 as 0, read and made, and round to nearest, for as long
// as it lives; then the thread is as it was.
//
// The mixer's and the device's threads hold one from their first moment. The game's never does: its
// float mode belongs to the game, also where it mixes, as a repeatable run does.
class AudioFloatMode {
public:
    AudioFloatMode() noexcept : m_before(mode()) { set_mode((m_before & ~kRounding) | kFlush); }

    ~AudioFloatMode() { set_mode(m_before); }

    AudioFloatMode(const AudioFloatMode&) = delete;
    AudioFloatMode& operator=(const AudioFloatMode&) = delete;

private:
#if defined(OPENRAC_TAUNTER_SSE)
    // MXCSR: flush to zero, bit 15, and denormals are zero, bit 6.
    static constexpr std::uint64_t kFlush = 0x8040;
    // The rounding, bits 13 and 14: 0 is to nearest.
    static constexpr std::uint64_t kRounding = 0x6000;

    // Returns the thread's float mode.
    static std::uint64_t mode() noexcept { return _mm_getcsr(); }

    // Sets it.
    static void set_mode(std::uint64_t mode) noexcept { _mm_setcsr(static_cast<unsigned>(mode)); }
#elif defined(__aarch64__)
    // FPCR: flush to zero, bit 24, for both.
    static constexpr std::uint64_t kFlush = std::uint64_t{1} << 24;
    // The rounding, bits 22 and 23: 0 is to nearest.
    static constexpr std::uint64_t kRounding = std::uint64_t{3} << 22;

    // Returns the thread's float mode.
    static std::uint64_t mode() noexcept {
        std::uint64_t value = 0;

        __asm__ __volatile__("mrs %0, fpcr" : "=r"(value));

        return value;
    }

    // Sets it.
    static void set_mode(std::uint64_t mode) noexcept {
        __asm__ __volatile__("msr fpcr, %0" : : "r"(mode));
    }
#else
    // A processor without the mode counts slower and is right all the same.
    static constexpr std::uint64_t kFlush = 0;
    static constexpr std::uint64_t kRounding = 0;

    static std::uint64_t mode() noexcept { return 0; }

    static void set_mode(std::uint64_t /*mode*/) noexcept {}
#endif

    std::uint64_t m_before;  // The thread's mode before.
};

}  // namespace openrac::taunter
