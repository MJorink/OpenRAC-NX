// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A movie's sound on its way to the bus (movie_player.h).

#include "taunter/streams/movie_player.h"

#include <algorithm>

#include "taunter/mix/tail_buffer.h"

namespace openrac::taunter {
namespace {

// What there must be again before a sound that ran dry goes on: 20 ms.
constexpr std::int64_t kEnough = 960;

}  // namespace

std::size_t MoviePlayer::push(std::span<const std::int16_t> frames) noexcept {
    const std::int64_t written = m_written.load(std::memory_order_relaxed);
    const std::int64_t room = kRoom - (written - m_read.load(std::memory_order_acquire));
    const std::int64_t count = std::min(static_cast<std::int64_t>(frames.size() / 2), room);

    // Frame by frame, both sides.
    for (std::int64_t n = 0; n < count; ++n) {
        const auto to = static_cast<std::size_t>((written + n) % kRoom) * 2;

        m_samples[to] = frames[static_cast<std::size_t>(n) * 2];
        m_samples[to + 1] = frames[static_cast<std::size_t>(n) * 2 + 1];
    }

    m_written.store(written + count, std::memory_order_release);

    return static_cast<std::size_t>(count);
}

bool MoviePlayer::take_mark(MovieMark& mark) noexcept {
    const MovieMark* const oldest = m_marks.front();

    // None.
    if (oldest == nullptr) {
        return false;
    }

    mark = *oldest;
    m_marks.pop();

    return true;
}

void MoviePlayer::leave_out(Mixer& mixer) noexcept {
    const std::int64_t read = m_read.load(std::memory_order_relaxed);
    const std::int64_t to = m_cut.load(std::memory_order_acquire);

    // Nothing, as nearly always.
    if (to <= read) {
        return;
    }

    const auto left = std::min<std::int64_t>(to - read, kPauseFade);

    // It goes out from where it was.
    if (m_level.now() > 0.0f && mixer.leaves()) {
        NextFrames next;
        const std::span<float> part = next.first(static_cast<std::int32_t>(left));

        for (std::int64_t n = 0; n < left; ++n) {
            const float level = m_level.next();

            part[static_cast<std::size_t>(n) * 2] = sample(read + n, 0) * level;
            part[static_cast<std::size_t>(n) * 2 + 1] = sample(read + n, 1) * level;
        }

        mixer.leave(Bus::Movie, part);
    }

    m_level = Ramp(0.0f);
    m_read.store(to, std::memory_order_release);
}

void MoviePlayer::mix(Mixer& mixer, std::size_t frames) noexcept {
    const std::int64_t read = m_read.load(std::memory_order_relaxed);
    const std::int64_t there = m_written.load(std::memory_order_acquire) - read;
    const std::int64_t count = std::min(static_cast<std::int64_t>(frames), there);

    // None plays; or it ran dry, and waits until it is sure to last.
    if (count == 0 || (m_level.target() == 0.0f && m_level.still() && there < kEnough)) {
        m_level = Ramp(0.0f);
        return;
    }

    // At its beginning it is as loud as it is made; after a gap it comes back.
    if (m_level.target() == 0.0f && m_level.still()) {
        m_level.go_to(1.0f, read == m_cut.load(std::memory_order_relaxed) ? 0 : kPauseFade);
    }

    // What there is does not last for the next quanta: down in time.
    if (there < count + kPauseFade && m_level.target() != 0.0f) {
        m_level.go_to(0.0f, static_cast<std::int32_t>(std::min<std::int64_t>(there, kPauseFade)));
    } else if (there >= count + kEnough && m_level.target() == 0.0f) {
        m_level.go_to(1.0f, kPauseFade);
    }

    const std::span<float> out = mixer.bus(Bus::Movie).use();

    // Frame by frame.
    for (std::int64_t n = 0; n < count; ++n) {
        const float level = m_level.next();

        out[static_cast<std::size_t>(n) * 2] += sample(read + n, 0) * level;
        out[static_cast<std::size_t>(n) * 2 + 1] += sample(read + n, 1) * level;
    }

    m_read.store(read + count, std::memory_order_release);
}

void MoviePlayer::note(std::int64_t frame) noexcept {
    // Nobody has pushed anything yet.
    if (m_written.load(std::memory_order_relaxed) == 0) {
        return;
    }

    (void)m_marks.push({frame, m_read.load(std::memory_order_relaxed)});
}

}  // namespace openrac::taunter
