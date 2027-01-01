// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The program's sound engine for the host program's own C++: what the games' contract
// (openrac/sound_engine.h) has no need of, the output's clock and the scenes' above all.

#pragma once

#include "taunter/api/types.h"

namespace openrac::taunter {
class Engine;
}

namespace openrac {

// Returns the engine behind the contract, made at the first use of either. The program's, and never
// destroyed. Which thread may call what is in taunter/api/engine.h.
taunter::Engine& sound_engine();

// Says what sets the game's sound apart (GameProfile::sound). Before the first
// sound_engine(), which takes it as it finds it.
void set_game_sound(const taunter::GameSound& game);

}  // namespace openrac
