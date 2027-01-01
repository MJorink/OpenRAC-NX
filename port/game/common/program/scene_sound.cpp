// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The arithmetic of a scene's drift (scene_sound.h).

#include "program/scene_sound.h"

#include <cmath>

namespace openrac::program {
namespace {

// The nanoseconds of one frame of the engine's output, 48,000 a second.
constexpr double kFrameNs = 1e9 / 48'000;

// Nanoseconds to the milliseconds a drift is told in.
constexpr double kNsPerMs = 1e6;

}  // namespace

std::vector<SceneDrift> SceneSound::tick(
    std::int64_t now_ns, std::span<const openrac_stream_state> recordings
) {
    // Each recording is seen again below, or has ended.
    for (auto& [handle, followed] : m_followed) {
        followed.seen = false;
    }

    // Every recording that is moving is followed, from the first tick it is heard on.
    for (const openrac_stream_state& recording : recordings) {
        // A paused recording waits on purpose, and one not heard yet has nothing to compare.
        if (recording.paused != 0 || recording.heard == 0) {
            continue;
        }

        const auto [at, is_new] = m_followed.try_emplace(recording.handle);
        Followed& followed = at->second;

        followed.seen = true;

        // The first tick is the place both sides are measured from.
        if (is_new) {
            followed.from_ns = now_ns;
            followed.from_held = m_held_ns;
            followed.from_heard = recording.heard;
            followed.drift.group = recording.group;
            followed.drift.rate = recording.rate;
            continue;
        }

        follow(followed, now_ns, recording);
    }

    std::vector<SceneDrift> ended;

    // What was not seen is over; its drift stands as of the tick before.
    std::erase_if(m_followed, [&ended](const auto& entry) {
        // Still moving.
        if (entry.second.seen) {
            return false;
        }

        ended.push_back(entry.second.drift);
        return true;
    });

    return ended;
}

void SceneSound::follow(
    Followed& followed, std::int64_t now_ns, const openrac_stream_state& recording
) const {
    ++followed.ticks;
    const auto held_ns = static_cast<double>(m_held_ns - followed.from_held);
    const double passed_ns = static_cast<double>(now_ns - followed.from_ns) - held_ns;
    const double picture_ns = static_cast<double>(followed.ticks) * m_tick_ns;
    const double sound_ns =
        (static_cast<double>(recording.heard) - static_cast<double>(followed.from_heard))
        * kFrameNs;
    SceneDrift& drift = followed.drift;

    drift.length_ms = passed_ns / kNsPerMs;
    drift.held_ms = held_ns / kNsPerMs;
    drift.picture_ms = (passed_ns - picture_ns) / kNsPerMs;
    drift.sound_ms = (sound_ns - passed_ns) / kNsPerMs;
    drift.last_ms = drift.picture_ms + drift.sound_ms;

    // The largest is kept with its sign, which says who was early.
    if (std::abs(drift.last_ms) > std::abs(drift.largest_ms)) {
        drift.largest_ms = drift.last_ms;
    }
}

}  // namespace openrac::program
