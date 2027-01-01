// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game thread's half of a movie's sound: the movie's player pushes it, and asks which of it is heard at a
// time, for the picture to follow. That is what leaves the speaker, a device's own delay included.

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>

#include "taunter/api/engine.h"
#include "taunter/control/timeline.h"
#include "taunter/streams/movie_player.h"
#include "taunter/streams/scene_sync.h"

namespace openrac::taunter {

// How far the ear is behind the time of day, in frames of the mix: smooth, so that a new device or a system
// that changes its word moves a picture by one blank in ten at most, and never back.
//
// A value type.
class HeardDelay {
public:
    // Forgets it: the next word is taken as it is.
    void restart() noexcept { m_known = false; }

    // Returns the mix's frame heard at `time_ns`, when the word is now that it is `heard`; or nothing, for
    // what was known goes on. The times grow.
    [[nodiscard]] double frame_at(std::int64_t time_ns, std::optional<double> heard) noexcept;

private:
    bool m_known = false;     // Whether the rest says anything.
    std::int64_t m_then = 0;  // The last time.
    double m_behind =
        0.0;  // The frames 48,000 a second would have made of that, less the one heard.
};

// The movies' sound. The game's thread's alone. Neither copyable nor movable; it refers to parts of the engine,
// which outlive it.
class MovieFeed final : public MovieSound {
public:
    // Pushes to `player`, and goes by `timeline` and what `link` says is heard.
    MovieFeed(MoviePlayer& player, const Timeline& timeline, const HeardLink& link)
        : m_player(player),
          m_timeline(timeline),
          m_link(link) {}

    void begin() override;

    std::size_t push(std::span<const std::int16_t> frames) override {
        return m_player.push(frames);
    }

    [[nodiscard]] std::size_t queued() const override {
        return static_cast<std::size_t>(m_player.queued());
    }

    double heard(std::int64_t ahead_ns) override;

    void stop() override { m_player.cut(); }

private:
    // Returns the frame of the mix that is heard `ahead_ns` from now. Without an output that is all of it.
    [[nodiscard]] double frame_heard(std::int64_t ahead_ns);
    // Returns the frame of the mix that is heard at `time_ns` by the output's word; nothing without one.
    [[nodiscard]] std::optional<double> heard_frame(std::int64_t time_ns) const;

    MoviePlayer& m_player;       // The mixer's half.
    const Timeline& m_timeline;  // The engine's.
    const HeardLink& m_link;     // The engine's.
    std::deque<MovieMark>
        m_marks;              // Where the movie was, as far back as anything is not heard yet.
    HeardDelay m_delay;       // Smooths what is heard.
    std::int64_t m_from = 0;  // The frames pushed before this movie.
    double m_heard = 0.0;     // The last answer.
};

}  // namespace openrac::taunter
