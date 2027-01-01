// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The Clean filter's sum for Intel's and AMD's processors (sinc.h): SSE2, which all of them have that the
// port runs on, and AVX2 with FMA, eight numbers at a time, for those that say they have it.

#include <cstddef>
#include <cstdint>

#include "taunter/dsp/sinc.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <cpuid.h>
#include <immintrin.h>

// Lets the compiler use a processor's newer instructions in one function: the program as a whole is for
// all of them.
#define OPENRAC_AVX2 __attribute__((target("avx2,fma")))
#endif

namespace openrac::taunter::sinc {

#if defined(__x86_64__) || defined(_M_X64)

namespace {

// ---- SSE2 ----

// Returns the four weights from frame `n` on.
inline __m128 weights(const Point& point, std::ptrdiff_t n, __m128 between) noexcept {
    const __m128 weight = _mm_loadu_ps(point.weights + n);
    const __m128 next = _mm_loadu_ps(point.weights + n + kTaps);

    return _mm_add_ps(weight, _mm_mul_ps(_mm_sub_ps(next, weight), between));
}

// Returns the sum of the four numbers.
inline float total(__m128 four) noexcept {
    const __m128 two = _mm_add_ps(four, _mm_movehl_ps(four, four));

    return _mm_cvtss_f32(_mm_add_ss(two, _mm_shuffle_ps(two, two, 1)));
}

void mono_sse2(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (std::size_t i = 0; i < count; ++i) {
        const __m128 between = _mm_set1_ps(points[i].between);
        __m128 sum = _mm_setzero_ps();

        // Eight frames at a time, made 32 bits wide in two halves.
        for (std::ptrdiff_t n = 0; n < kTaps; n += 8) {
            const __m128i frames =
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(points[i].first + n));
            const __m128i low = _mm_srai_epi32(_mm_unpacklo_epi16(frames, frames), 16);
            const __m128i high = _mm_srai_epi32(_mm_unpackhi_epi16(frames, frames), 16);

            sum = _mm_add_ps(sum, _mm_mul_ps(_mm_cvtepi32_ps(low), weights(points[i], n, between)));
            sum = _mm_add_ps(
                sum, _mm_mul_ps(_mm_cvtepi32_ps(high), weights(points[i], n + 4, between))
            );
        }

        out[i] = total(sum) * kScale;
    }
}

void stereo_sse2(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (std::size_t i = 0; i < count; ++i) {
        const __m128 between = _mm_set1_ps(points[i].between);
        __m128 left = _mm_setzero_ps();
        __m128 right = _mm_setzero_ps();

        // Four frames at a time: a frame is 32 bits, the left side in the lower half.
        for (std::ptrdiff_t n = 0; n < kTaps; n += 4) {
            const __m128i frames =
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(points[i].first + n * 2));
            const __m128 weight = weights(points[i], n, between);
            const __m128i lefts = _mm_srai_epi32(_mm_slli_epi32(frames, 16), 16);
            const __m128i rights = _mm_srai_epi32(frames, 16);

            left = _mm_add_ps(left, _mm_mul_ps(_mm_cvtepi32_ps(lefts), weight));
            right = _mm_add_ps(right, _mm_mul_ps(_mm_cvtepi32_ps(rights), weight));
        }

        out[i * 2] = total(left) * kScale;
        out[i * 2 + 1] = total(right) * kScale;
    }
}

// ---- AVX2 ----

// Returns the eight weights from frame `n` on.
OPENRAC_AVX2 inline __m256 weights_avx2(
    const Point& point, std::ptrdiff_t n, __m256 between
) noexcept {
    const __m256 weight = _mm256_loadu_ps(point.weights + n);
    const __m256 next = _mm256_loadu_ps(point.weights + n + kTaps);

    return _mm256_fmadd_ps(_mm256_sub_ps(next, weight), between, weight);
}

// Returns the sum of the eight numbers.
OPENRAC_AVX2 inline float total_avx2(__m256 eight) noexcept {
    const __m128 four = _mm_add_ps(_mm256_castps256_ps128(eight), _mm256_extractf128_ps(eight, 1));
    const __m128 two = _mm_add_ps(four, _mm_movehl_ps(four, four));

    return _mm_cvtss_f32(_mm_add_ss(two, _mm_shuffle_ps(two, two, 1)));
}

// Returns the eight frames of one channel at `at`.
OPENRAC_AVX2 inline __m256 frames_avx2(const std::int16_t* at) noexcept {
    const __m128i frames = _mm_loadu_si128(reinterpret_cast<const __m128i*>(at));

    return _mm256_cvtepi32_ps(_mm256_cvtepi16_epi32(frames));
}

OPENRAC_AVX2 void mono_avx2(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (std::size_t i = 0; i < count; ++i) {
        const Point& point = points[i];
        const __m256 between = _mm256_set1_ps(point.between);
        __m256 sum = _mm256_setzero_ps();
        __m256 other = _mm256_setzero_ps();

        // Sixteen frames at a time in two sums, so that neither waits for the other.
        for (std::ptrdiff_t n = 0; n < kTaps; n += 16) {
            sum =
                _mm256_fmadd_ps(frames_avx2(point.first + n), weights_avx2(point, n, between), sum);
            other = _mm256_fmadd_ps(
                frames_avx2(point.first + n + 8), weights_avx2(point, n + 8, between), other
            );
        }

        out[i] = total_avx2(_mm256_add_ps(sum, other)) * kScale;
    }
}

OPENRAC_AVX2 void stereo_avx2(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (std::size_t i = 0; i < count; ++i) {
        const Point& point = points[i];
        const __m256 between = _mm256_set1_ps(point.between);
        __m256 left = _mm256_setzero_ps();
        __m256 right = _mm256_setzero_ps();

        // Eight frames at a time: a frame is 32 bits, the left side in the lower half.
        for (std::ptrdiff_t n = 0; n < kTaps; n += 8) {
            const __m256i frames =
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(point.first + n * 2));
            const __m256 weight = weights_avx2(point, n, between);
            const __m256i lefts = _mm256_srai_epi32(_mm256_slli_epi32(frames, 16), 16);
            const __m256i rights = _mm256_srai_epi32(frames, 16);

            left = _mm256_fmadd_ps(_mm256_cvtepi32_ps(lefts), weight, left);
            right = _mm256_fmadd_ps(_mm256_cvtepi32_ps(rights), weight, right);
        }

        out[i * 2] = total_avx2(left) * kScale;
        out[i * 2 + 1] = total_avx2(right) * kScale;
    }
}

// Returns the registers the system keeps for a program (XCR0): bits 1 and 2 for those AVX uses.
unsigned kept_registers() noexcept {
    unsigned low = 0;
    unsigned high = 0;

    __asm__ __volatile__("xgetbv" : "=a"(low), "=d"(high) : "c"(0));

    return low;
}

}  // namespace

Sums sse2() noexcept {
    return {.mono = &mono_sse2, .stereo = &stereo_sse2};
}

Sums avx2() noexcept {
    return {.mono = &mono_avx2, .stereo = &stereo_avx2};
}

bool has_avx2() noexcept {
    // What the processor says of itself: leaf 1's word C has FMA, that the system keeps the registers,
    // and AVX in bits 12, 27 and 28; leaf 7's word B has AVX2 in bit 5.
    constexpr unsigned kFirst = 1u << 12 | 1u << 27 | 1u << 28;
    constexpr unsigned kAvx2 = 1u << 5;
    unsigned a = 0;
    unsigned b = 0;
    unsigned c = 0;
    unsigned d = 0;

    // Too old to say, or without them.
    if (__get_cpuid(1, &a, &b, &c, &d) == 0 || (c & kFirst) != kFirst
        || (kept_registers() & 6) != 6) {
        return false;
    }

    return __get_cpuid_count(7, 0, &a, &b, &c, &d) != 0 && (b & kAvx2) != 0;
}

#else

Sums sse2() noexcept {
    return {};
}

Sums avx2() noexcept {
    return {};
}

bool has_avx2() noexcept {
    return false;
}

#endif

}  // namespace openrac::taunter::sinc
