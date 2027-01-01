// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How far the recordings of a scene run from its picture. A scene waits for its recording, starts
// it and then counts ticks, never asking again where the recording is, so whatever parts the two
// stays to its end (docs/taunter/SYNC.md). This measures it and says which side it came from; it
// changes nothing.
//
// Both sides are measured from the first tick on which a recording is heard, against the clock:
// the picture by the ticks run, the sound by the frames heard. What was wrong at the start, and
// what the device adds after it has taken the sound, are not in it.

#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <vector>

#include "openrac/sound_engine.h"

namespace openrac::program {

// How far one recording and the picture came apart, in milliseconds; above 0 the sound is early.
struct SceneDrift {
    std::int32_t group = 0;   // The recording's volume group.
    std::uint32_t rate = 0;   // Its rate in hertz.
    double length_ms = 0.0;   // How long it was followed.
    double largest_ms = 0.0;  // The drift farthest from 0.
    double last_ms = 0.0;     // The drift at the end: the sum of the two below.
    double picture_ms = 0.0;  // The part of it from ticks that came late, or early below 0.
    double sound_ms = 0.0;    // The part from the sound: its clock, and gaps, which are below 0.
    double held_ms = 0.0;     // How long the game stood and the sound waited, in neither part.
};

// Follows the recordings of scenes, tick by tick. A value type; the game's thread alone uses one.
class SceneSound {
public:
    // Follows recordings that were made for a picture of `video_rate` ticks a second (scene_report.h), at
    // most a thousandth from those the game runs.
    explicit SceneSound(double video_rate) : m_tick_ns(1e9 / video_rate) {}

    // Counts `held_ns` in which the game stood and the sound waited for it
    // (openrac_sound_take_held_ns).
    void add_held(std::int64_t held_ns) { m_held_ns += held_ns; }

    // Takes one tick of a scene at `now_ns` of the steady clock, with every recording there is.
    // Returns the drift of each recording that ended or was paused since the last tick.
    std::vector<SceneDrift> tick(
        std::int64_t now_ns, std::span<const openrac_stream_state> recordings
    );

    // Ends the scene. Returns the drift of each recording it still had.
    std::vector<SceneDrift> end() { return tick(0, {}); }

private:
    // One recording followed: where everything stood when it was first heard, and its drift so far.
    struct Followed {
        std::int64_t from_ns = 0;      // The clock then.
        std::int64_t from_held = 0;    // m_held_ns then.
        std::uint64_t from_heard = 0;  // The frames of it heard by then.
        std::uint64_t ticks = 0;       // The ticks since.
        SceneDrift drift;              // Up to the last tick it was seen on.
        bool seen = false;             // True when this tick's recordings hold it.
    };

    // Moves `followed` on to `now_ns`, a tick later, with `recording` as it is now.
    void follow(
        Followed& followed, std::int64_t now_ns, const openrac_stream_state& recording
    ) const;

    double m_tick_ns;                              // A tick's length in nanoseconds.
    std::int64_t m_held_ns = 0;                    // The time held since the start.
    std::map<std::uint32_t, Followed> m_followed;  // By the recording's handle.
};

}  // namespace openrac::program
