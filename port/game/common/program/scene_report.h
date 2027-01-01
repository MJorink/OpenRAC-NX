// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the program knows and says of a scene that the sound engine keeps with its picture
// (taunter/streams/scene_sync.h): the rate each game's recordings were made for, what the output did
// meanwhile, and the line in the log when the scene is over.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "taunter/output/device.h"
#include "taunter/streams/scene_sync.h"

namespace openrac::program {

// Returns the ticks a second the recordings of `game` (openrac_game.id) were made for: the plan's V, whose
// reasons are in docs/taunter/SYNC.md. A game it does not know has its `tick_rate`.
double video_rate(std::string_view game, int tick_rate);

// The engine's output, for the log and the debug overlay.
struct SoundClock {
    bool there = false;                           // Whether there is one. Else nothing here counts.
    taunter::Trust trust = taunter::Trust::None;  // How it knows what is heard.
    double device_ms = 0.0;       // From the device's taking a frame to its being heard.
    double ring_ms = 0.0;         // What is mixed ahead of the device.
    double drift_ppm = 0.0;       // How much faster than time the device's clock is.
    std::uint32_t underruns = 0;  // The gaps there were since the start.
    std::uint32_t opens = 0;      // How often a device was opened.
};

// Returns it. The main thread's.
SoundClock sound_clock();

// What can part a scene's recording from its picture, and by how much it did.
struct SceneCauses {
    double tick_rate = 60.0;   // The ticks a second the game means to run,
    double video_rate = 60.0;  // and those its recordings were made for.
    SoundClock before;         // The output as the scene began,
    SoundClock now;            // and now.
};

// Returns which of the causes S1 to S6 (docs/taunter/SYNC.md) took part, as "S1 S6"; "none" for none.
std::string scene_causes(const taunter::SceneReport& report, const SceneCauses& causes);

// Returns the line for the log.
std::string scene_line(const taunter::SceneReport& report, const SceneCauses& causes, int level);

}  // namespace openrac::program
