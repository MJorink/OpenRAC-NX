// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Underwater: a low-pass on all but the port's menu and the voice chat while the camera is under water.

#pragma once

#include <memory>

#include "taunter/effects/blended.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// What water lets through. START VALUE.
using WaterFilter = DullFilter<700>;

// Its row.
constexpr EffectRow kUnderwater{
    .info =
        {.name = "underwater",
         .label = "Under water",
         .help = "Everything is dull while the camera is under water.",
         .needs = kNeedsWater,
         .mod_number = 4},
    .make = []() -> std::unique_ptr<Effect> {
        return std::make_unique<BlendedEffect<WaterFilter>>();
    },
    .place = EffectPlace::World,
    .amount = [](const SoundFacts& facts) noexcept { return facts.world.underwater ? 1.0f : 0.0f; },
};

}  // namespace openrac::taunter
