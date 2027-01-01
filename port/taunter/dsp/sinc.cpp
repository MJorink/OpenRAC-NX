// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The Clean filter's sum in plain C++, which the others are tested against (sinc.h).

#include "taunter/dsp/sinc.h"

#include <cstddef>

namespace openrac::taunter::sinc {
namespace {

// Works out the points of a sample in kChannels channels.
template <std::ptrdiff_t kChannels>
void sum(const Point* points, std::size_t count, float* out) noexcept {
    // Each point.
    for (const Point* point = points; point != points + count; ++point) {
        // Each side.
        for (std::ptrdiff_t side = 0; side < kChannels; ++side) {
            float total = 0.0f;

            // Each frame, with a weight in between those of two steps.
            for (std::ptrdiff_t n = 0; n < kTaps; ++n) {
                const float weight = point->weights[n];
                const float next = point->weights[n + kTaps];

                total += static_cast<float>(point->first[n * kChannels + side])
                         * (weight + (next - weight) * point->between);
            }

            *out++ = total * kScale;
        }
    }
}

}  // namespace

Sums plain() noexcept {
    return {.mono = &sum<1>, .stereo = &sum<2>};
}

}  // namespace openrac::taunter::sinc
