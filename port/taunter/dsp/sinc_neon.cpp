// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The Clean filter's sum for Arm's 64-bit processors, all of which have NEON (sinc.h).

#include <cstddef>
#include <cstdint>

#include "taunter/dsp/sinc.h"

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace openrac::taunter::sinc {

#if defined(__aarch64__)

namespace {

// Returns the four weights from frame `n` on.
inline float32x4_t weights(const Point& point, std::ptrdiff_t n) noexcept {
    const float32x4_t weight = vld1q_f32(point.weights + n);
    const float32x4_t next = vld1q_f32(point.weights + n + kTaps);

    return vfmaq_n_f32(weight, vsubq_f32(next, weight), point.between);
}

void mono(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (std::size_t i = 0; i < count; ++i) {
        const Point& point = points[i];
        float32x4_t sum = vdupq_n_f32(0.0f);
        float32x4_t other = vdupq_n_f32(0.0f);

        // Eight frames at a time in two sums, so that neither waits for the other.
        for (std::ptrdiff_t n = 0; n < kTaps; n += 8) {
            const int16x8_t frames = vld1q_s16(point.first + n);

            sum = vfmaq_f32(sum, vcvtq_f32_s32(vmovl_s16(vget_low_s16(frames))), weights(point, n));
            other = vfmaq_f32(other, vcvtq_f32_s32(vmovl_high_s16(frames)), weights(point, n + 4));
        }

        out[i] = vaddvq_f32(vaddq_f32(sum, other)) * kScale;
    }
}

void stereo(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (std::size_t i = 0; i < count; ++i) {
        const Point& point = points[i];
        float32x4_t left = vdupq_n_f32(0.0f);
        float32x4_t right = vdupq_n_f32(0.0f);

        // Four frames at a time, the sides taken apart as they are read.
        for (std::ptrdiff_t n = 0; n < kTaps; n += 4) {
            const int16x4x2_t frames = vld2_s16(point.first + n * 2);
            const float32x4_t weight = weights(point, n);

            left = vfmaq_f32(left, vcvtq_f32_s32(vmovl_s16(frames.val[0])), weight);
            right = vfmaq_f32(right, vcvtq_f32_s32(vmovl_s16(frames.val[1])), weight);
        }

        out[i * 2] = vaddvq_f32(left) * kScale;
        out[i * 2 + 1] = vaddvq_f32(right) * kScale;
    }
}

}  // namespace

Sums neon() noexcept {
    return {.mono = &mono, .stereo = &stereo};
}

#else

Sums neon() noexcept {
    return {};
}

#endif

}  // namespace openrac::taunter::sinc
