// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The grains of a sound's script: tones, waits, loops, random choices, registers. The numbers and
// their meaning are 989snd's, as OpenGOAL names them (game/sound/989snd, ISC License, Copyright (c)
// 2020-2026 OpenGOAL Team).

#pragma once

#include "taunter/sequencer/library.h"
#include "taunter/sequencer/script.h"

namespace openrac::taunter {

// The grains one script may run without time passing. A script that loops with no wait in the loop
// never gets past it: it would hold the mixer thread for ever, and all sound with it. The most in the
// banks of the three games is 251 (measured, tests/taunter/disc_banks.cpp's plays).
constexpr int kMostGrainsAtOnce = 4096;

// Runs the grains of `script` that are due: the one it is at, and those after it that do not wait.
// Ends the script when that would go on for ever.
void run_due_grains(Script& script, Library& library) noexcept;
// Runs what follows the OnStopMarker of `script`, which is stopped, to its end. Returns false when
// nothing does.
bool run_stopped_grains(Script& script, Library& library) noexcept;

}  // namespace openrac::taunter
