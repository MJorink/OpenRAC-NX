// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The filters for headphones (hrtf.h).

#include "taunter/spatial/hrtf.h"

#include <algorithm>
#include <utility>

namespace openrac::taunter {
namespace {

// By direction, then ear, then tap, a 32,768th each.
constexpr std::array<std::int16_t, kHrtfDirections * 2 * kHrtfTaps> kData{
#include "taunter/spatial/hrtf_data.inc"
};

// Each direction with its mirror image (hrtf.h has their order); the front and the back are their own.
constexpr std::array<std::pair<std::size_t, std::size_t>, 9> kPairs{
    {{0, 0}, {4, 4}, {1, 7}, {2, 6}, {3, 5}, {8, 11}, {9, 10}, {12, 15}, {13, 14}}
};

static_assert(kPairs.size() * 2 - 2 == kHrtfDirections);

// Returns the tap `tap` of the ear `ear`, 0 the left one, for `direction`.
constexpr float tap_of(std::size_t direction, std::size_t ear, std::size_t tap) noexcept {
    return static_cast<float>(kData[(direction * 2 + ear) * kHrtfTaps + tap]) / 32'768.0f;
}

// Adds `Count` frames at `line`, which has those of a filter's length before it, through `taps` to `out`.
//
// The sums of so many frames at once, tap by tap: as the count is fixed, every compiler keeps them in registers and adds
// several in one step.
template <std::size_t Count>
void add_block(const float* line, const std::array<float, kHrtfTaps>& taps, float* out) noexcept {
    std::array<float, Count> sums{};

    for (std::size_t tap = 0; tap < kHrtfTaps; ++tap) {
        const float by = taps[tap];
        const float* const from = line - tap;

        for (std::size_t n = 0; n < Count; ++n) {
            sums[n] += by * from[n];
        }
    }

    for (std::size_t n = 0; n < Count; ++n) {
        out[n] += sums[n];
    }
}

// The same for as many frames as `out` has.
void add_filtered(
    const float* line, const std::array<float, kHrtfTaps>& taps, std::span<float> out
) noexcept {
    // As many as there are registers for, then what is left.
    constexpr std::size_t kMany = 32;
    constexpr std::size_t kFew = 8;
    std::size_t n = 0;

    for (; n + kMany <= out.size(); n += kMany) {
        add_block<kMany>(line + n, taps, out.data() + n);
    }

    for (; n + kFew <= out.size(); n += kFew) {
        add_block<kFew>(line + n, taps, out.data() + n);
    }

    for (; n < out.size(); ++n) {
        add_block<1>(line + n, taps, out.data() + n);
    }
}

}  // namespace

Hrtf::Hrtf() noexcept {
    std::size_t next = 0;

    // The sums first, of the front and the back too.
    for (std::size_t n = 0; n < kPairs.size(); ++n) {
        const auto [left, right] = kPairs[n];
        Filter& sum = m_filters[next++];

        sum.left = left;
        sum.right = right;

        // Half of both ears' together: the mirror image has the other half.
        for (std::size_t tap = 0; tap < kHrtfTaps; ++tap) {
            sum.taps[tap] = (tap_of(left, 0, tap) + tap_of(left, 1, tap)) / 2.0f;
        }
    }

    // Then the differences; the front and the back have none.
    for (const auto& [left, right] : kPairs) {
        if (left == right) {
            continue;
        }

        Filter& difference = m_filters[next++];

        difference.left = left;
        difference.right = right;
        difference.sign = -1.0f;

        for (std::size_t tap = 0; tap < kHrtfTaps; ++tap) {
            difference.taps[tap] = (tap_of(left, 0, tap) - tap_of(left, 1, tap)) / 2.0f;
        }
    }
}

void Hrtf::add_to(Feeds& feeds, std::span<float> out) noexcept {
    const std::size_t frames = feeds.size();
    bool any = false;

    // Filter by filter.
    for (std::size_t n = 0; n < m_filters.size(); ++n) {
        Filter& filter = m_filters[n];
        const bool left = feeds.used(kFrontFeeds + filter.left);
        const bool right = filter.right != filter.left && feeds.used(kFrontFeeds + filter.right);

        // Silent for so long that it remembers none of it.
        if (!left && !right && filter.sounds == 0) {
            continue;
        }

        // The first there is.
        if (!any) {
            for (std::array<float, Feeds::kRoom>& ear : m_ears) {
                std::fill_n(ear.begin(), frames, 0.0f);
            }

            any = true;
        }

        const std::span<float> now = std::span(filter.line).subspan(kHrtfTaps - 1, frames);

        std::ranges::fill(now, 0.0f);

        if (left) {
            std::ranges::copy(feeds.frames(kFrontFeeds + filter.left), now.begin());
        }

        if (right) {
            const std::span<const float> other = feeds.frames(kFrontFeeds + filter.right);

            for (std::size_t frame = 0; frame < frames; ++frame) {
                now[frame] += filter.sign * other[frame];
            }
        }

        filter.sounds = left || right ? kHrtfTaps : filter.sounds - std::min(filter.sounds, frames);
        add_filtered(
            now.data(), filter.taps, std::span(m_ears[n < kPairs.size() ? 0 : 1]).first(frames)
        );
        // The last ones are the next time's first.
        std::copy_n(
            filter.line.begin() + static_cast<std::ptrdiff_t>(frames),
            kHrtfTaps - 1,
            filter.line.begin()
        );
    }

    if (!any) {
        return;
    }

    // Frame by frame, both ears.
    for (std::size_t n = 0; n < frames; ++n) {
        out[n * 2] += m_ears[0][n] + m_ears[1][n];
        out[n * 2 + 1] += m_ears[0][n] - m_ears[1][n];
    }
}

void Hrtf::clear() noexcept {
    for (Filter& filter : m_filters) {
        filter.line.fill(0.0f);
        filter.sounds = 0;
    }
}

}  // namespace openrac::taunter
