// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What of a movie is heard (movie_feed.h).

#include "taunter/control/movie_feed.h"

#include <algorithm>
#include <limits>

namespace openrac::taunter {
namespace {

constexpr double kFramesPerNs = 48'000.0 / 1e9;
// One blank in ten.
constexpr double kMostMove = 0.1;

}  // namespace

double HeardDelay::frame_at(std::int64_t time_ns, std::optional<double> heard) noexcept {
    const double now = static_cast<double>(time_ns) * kFramesPerNs;

    // The first word.
    if (!m_known && heard) {
        m_known = true;
        m_then = time_ns;
        m_behind = now - *heard;
    }

    const double passed =
        static_cast<double>(std::max<std::int64_t>(time_ns - m_then, 0)) * kFramesPerNs;

    // Towards the new one, as slowly as nobody sees.
    if (heard) {
        m_behind += std::clamp(now - *heard - m_behind, -passed * kMostMove, passed * kMostMove);
    }

    m_then = std::max(m_then, time_ns);

    return now - m_behind;
}

void MovieFeed::begin() {
    MovieMark mark;

    // What is left of the last one, and where that was.
    m_player.cut();

    while (m_player.take_mark(mark)) {
    }

    m_marks.clear();
    m_delay.restart();
    m_from = m_player.pushed();
    m_heard = 0.0;
}

std::optional<double> MovieFeed::heard_frame(std::int64_t time_ns) const {
    const HeardClock* const clock = m_link.clock.load(std::memory_order_acquire);

    // The speaker's.
    if (clock != nullptr && clock->trust() != Trust::None) {
        return clock->frame_at(time_ns)
               - static_cast<double>(m_link.limiter.load(std::memory_order_relaxed))
               - static_cast<double>(m_link.extra_ns.load(std::memory_order_relaxed))
                     * kFramesPerNs;
    }

    return std::nullopt;
}

double MovieFeed::frame_heard(std::int64_t ahead_ns) {
    // Nothing here goes by the time: the ticks of a run that repeats mix, and the time of day is not to be in
    // what they are told.
    if (m_link.clock.load(std::memory_order_acquire) == nullptr && !m_timeline.running()) {
        return std::numeric_limits<double>::infinity();
    }

    const std::int64_t now = m_timeline.time_ns();
    std::optional<double> word = heard_frame(now);

    // No device: by the timer, which the mixer goes by then.
    if (!word && m_timeline.running()) {
        word = static_cast<double>(m_timeline.leaving());
    }

    return m_delay.frame_at(now, word) + static_cast<double>(ahead_ns) * kFramesPerNs;
}

double MovieFeed::heard(std::int64_t ahead_ns) {
    MovieMark mark;

    // What the mixer has said since.
    while (m_player.take_mark(mark)) {
        m_marks.push_back(mark);
    }

    const double frame = frame_heard(ahead_ns);

    // Those before the one that is heard are not needed again.
    while (m_marks.size() > 1 && static_cast<double>(m_marks[1].frame) <= frame) {
        m_marks.pop_front();
    }

    // Nothing of it is mixed yet, or heard.
    if (m_marks.empty() || frame < static_cast<double>(m_marks.front().frame)) {
        return m_heard / 48'000.0;
    }

    const MovieMark& before = m_marks.front();
    double played = static_cast<double>(before.played - m_from);

    // Between two marks; past the last it stands until there is another.
    if (m_marks.size() > 1) {
        const MovieMark& after = m_marks[1];

        played += static_cast<double>(after.played - before.played)
                  * (frame - static_cast<double>(before.frame))
                  / static_cast<double>(std::max<std::int64_t>(after.frame - before.frame, 1));
    }

    m_heard = std::max(m_heard, played);

    return m_heard / 48'000.0;
}

}  // namespace openrac::taunter
