// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Headphones: what a sound from each of sixteen directions becomes at the two ears, by the measurements of a
// dummy head (hrtf_data.inc). Every sound goes to the directions next to its own (panner.h), so the work is the
// same for one sound as for a hundred.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/spatial/layout.h"

namespace openrac::taunter {

// The directions: eight at the ears' height, every 45 degrees from the front to the left; then four 45 degrees up,
// from front left on, every 90; then the four below those.
constexpr std::size_t kHrtfRing = 8;
constexpr std::size_t kHrtfOthers = 4;
constexpr std::size_t kHrtfDirections = kHrtfRing + 2 * kHrtfOthers;
// The length of a filter.
constexpr std::size_t kHrtfTaps = 128;

static_assert(kFrontFeeds + kHrtfDirections == kMostFeeds);

// The filters with what they remember of the sound. The mixer thread's; about 30 KB.
//
// A head is as good as the same on both sides, and the data is made exactly so (port/tools/hrtf). So a direction and
// its mirror image are done as their sum, which is the same at both ears, and their difference, which is one ear's plus
// and the other's minus: sixteen filters, and not thirty-two.
class Hrtf {
public:
    Hrtf() noexcept;

    // Adds what the ears hear of the directions in `feeds`, from kFrontFeeds on, to `out`, interleaved stereo and as
    // long. A direction nothing came from for the length of a filter costs nothing.
    void add_to(Feeds& feeds, std::span<float> out) noexcept;
    // Forgets the sound.
    void clear() noexcept;

private:
    // One filter, on the sum of a direction and its mirror image, or on their difference.
    struct Filter {
        // The frames before the ones there are, then those.
        std::array<float, kHrtfTaps - 1 + Feeds::kRoom> line{};
        std::array<float, kHrtfTaps> taps{};  // The filter.
        std::size_t left = 0;                 // The direction on the left.
        std::size_t right = 0;   // The one on the right; the same for the front and the back.
        float sign = 1.0f;       // How the right one is added.
        std::size_t sounds = 0;  // The frames it is still heard for.
    };

    std::array<Filter, kHrtfDirections> m_filters{};  // The sums, then the differences.
    // What the first kSums have for both ears, and the others for the left one more than for the right.
    std::array<std::array<float, Feeds::kRoom>, 2> m_ears{};
};

}  // namespace openrac::taunter
