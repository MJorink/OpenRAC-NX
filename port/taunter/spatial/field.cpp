// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The field (field.h).

#include "taunter/spatial/field.h"

#include <algorithm>

namespace openrac::taunter {

bool Field::set_layout(Layout layout) noexcept {
    // As it was.
    if (layout == m_layout) {
        return false;
    }

    m_layout = layout;
    m_tails = {};
    m_tail_frames = 0;
    m_hrtf.clear();
    m_remembers = 0;

    return true;
}

void Field::begin(std::size_t frames) noexcept {
    m_feeds.clear(frames);
    m_used = m_tail_frames != 0 || m_remembers != 0;

    // Nothing was cut.
    if (m_tail_frames == 0) {
        return;
    }

    const std::size_t count = std::min(m_tail_frames, frames);

    // Feed by feed: what is left moves to the front, silence behind it.
    for (std::size_t feed = 0; feed < feeds_of(m_layout); ++feed) {
        std::array<float, static_cast<std::size_t>(kPauseFade)>& tail = m_tails[feed];

        std::copy_n(tail.begin(), count, m_feeds.use(feed).begin());
        std::shift_left(tail.begin(), tail.end(), static_cast<std::ptrdiff_t>(count));
        std::fill_n(tail.end() - static_cast<std::ptrdiff_t>(count), count, 0.0f);
    }

    m_tail_frames -= count;
}

void Field::leave(PlacedSound sound, std::span<float> mono) noexcept {
    const float step = 1.0f / static_cast<float>(mono.size());

    // The first is as loud as the sound was.
    for (std::size_t n = 0; n < mono.size(); ++n) {
        mono[n] *= 1.0f - static_cast<float>(n) * step;
    }

    m_left.clear(mono.size());
    sound.add_to(mono, m_left);

    // Those it is on.
    for (std::size_t feed = 0; feed < feeds_of(m_layout); ++feed) {
        if (!m_left.used(feed)) {
            continue;
        }

        const std::span<const float> frames = m_left.frames(feed);

        for (std::size_t n = 0; n < frames.size(); ++n) {
            m_tails[feed][n] += frames[n];
        }
    }

    m_tail_frames = std::max(m_tail_frames, mono.size());
}

void Field::finish(Ramp volume, std::span<float> front, std::span<float> around) noexcept {
    const std::size_t frames = m_feeds.size();

    // Silent.
    if (!m_used) {
        return;
    }

    bool any = false;

    // Each feed at the volume.
    for (std::size_t feed = 0; feed < feeds_of(m_layout); ++feed) {
        if (!m_feeds.used(feed)) {
            continue;
        }

        any = true;

        // As it is, as nearly always.
        if (volume.still() && volume.now() == 1.0f) {
            continue;
        }

        Ramp level = volume;

        for (float& sample : m_feeds.frames(feed)) {
            sample *= level.next();
        }
    }

    const std::size_t others = channels_of(m_layout) - kFrontFeeds;

    // The loudspeakers.
    for (std::size_t feed = 0; feed < kFrontFeeds + others; ++feed) {
        if (!m_feeds.used(feed)) {
            continue;
        }

        const std::span<const float> from = m_feeds.frames(feed);
        const std::size_t width = feed < kFrontFeeds ? kFrontFeeds : others;
        const std::span<float> to = feed < kFrontFeeds ? front : around;
        const std::size_t place = feed < kFrontFeeds ? feed : feed - kFrontFeeds;

        for (std::size_t n = 0; n < frames; ++n) {
            to[n * width + place] += from[n];
        }
    }

    // The ears.
    if (m_layout == Layout::Headphones) {
        m_hrtf.add_to(m_feeds, front);
        m_remembers = any ? kHrtfTaps : m_remembers - std::min(m_remembers, frames);
    }
}

}  // namespace openrac::taunter
