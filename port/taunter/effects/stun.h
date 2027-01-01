// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Stun: after a blast near by everything but the port's menu and the voice chat is dull and quieter for about a
// second, the more the nearer and the bigger it was. The game's own state is not asked: nobody is stunned but the
// ear.

#pragma once

#include <memory>

#include "taunter/effects/blended.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// What a stunned ear hears: the lows, 3 dB down. START VALUES.
using StunnedFilter = DullFilter<500, 70>;

// Its row.
constexpr EffectRow kStun{
    .info =
        {.name = "stun",
         .label = "Stunned by blasts",
         .help = "A blast near by dulls everything for a moment.",
         .needs = kNeedsBlasts},
    .make = []() -> std::unique_ptr<Effect> {
        return std::make_unique<BlendedEffect<StunnedFilter>>();
    },
    .place = EffectPlace::World,
    .amount = [](const SoundFacts& facts) noexcept { return facts.world.stun; },
};

}  // namespace openrac::taunter
