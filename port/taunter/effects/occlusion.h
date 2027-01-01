// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Occlusion: a sound behind a wall is dull, not only quiet. The games make some of theirs quieter there; this takes
// the highs, and a little of the rest. Which sounds are behind one comes from the game (EffectNeeds), a few lines a
// tick. A voice has half of it, so that it is still understood.

#pragma once

#include <memory>

#include "taunter/effects/blended.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// What a wall lets through: the lows, and those 4 dB down. START VALUES.
using WallFilter = DullFilter<900, 63>;

// Its row.
constexpr EffectRow kOcclusion{
    .info =
        {.name = "occlusion",
         .label = "Walls",
         .help = "Sounds behind a wall are dull, not only quiet.",
         .needs = kNeedsWalls,
         .mod_number = 1,
         .on_chat = true},
    .make = []() -> std::unique_ptr<Effect> {
        return std::make_unique<BlendedEffect<WallFilter>>();
    },
    .place = EffectPlace::Sounds,
    .amount =
        [](const SoundFacts& facts) noexcept {
            return facts.kind == SoundKind::Voice ? facts.spot.walls * 0.5f : facts.spot.walls;
        },
};

}  // namespace openrac::taunter
