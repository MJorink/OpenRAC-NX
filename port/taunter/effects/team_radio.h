// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Team radio: the voice of a team mate who is far away, or nowhere on the map, comes as over a radio: only the
// middle of it, and a little too loud for what carries it. As loud as it was, so that distance never silences one.

#pragma once

#include <algorithm>
#include <memory>
#include <span>

#include "taunter/dsp/biquad.h"
#include "taunter/effects/blended.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// The radio. START VALUES.
class RadioFilter {
public:
    // Changes the next frames.
    void run(std::span<float> frames) noexcept {
        m_high.run(frames);
        m_low.run(frames);

        // Pushed into a soft edge, and back to about its own level.
        for (float& sample : frames) {
            sample = edge(sample * kDrive) * kBack;
        }
    }

    // Forgets what it heard.
    void clear() noexcept {
        m_high.clear();
        m_low.clear();
    }

private:
    // Returns `x` held to 1 without a corner: about its hyperbolic tangent.
    static float edge(float x) noexcept {
        const float held = std::clamp(x, -3.0f, 3.0f);
        const float square = held * held;

        return held * (27.0f + square) / (27.0f + 9.0f * square);
    }

    static constexpr float kDrive = 3.0f;
    static constexpr float kBack = 0.45f;

    Biquad m_high{Pass::High, 400.0f};  // What the radio leaves out below,
    Biquad m_low{Pass::Low, 3'200.0f};  // and above.
};

// Its row.
constexpr EffectRow kTeamRadio{
    .info =
        {.name = "team_radio",
         .label = "Team radio",
         .help = "Team mates near by speak from where they are, those far away over a radio.",
         .needs = kNeedsTeam,
         .mod_number = 5,
         .on_chat = true},
    .make = []() -> std::unique_ptr<Effect> {
        return std::make_unique<BlendedEffect<RadioFilter>>();
    },
    .place = EffectPlace::Sounds,
    .amount = [](const SoundFacts& facts) noexcept { return facts.spot.radio; },
};

}  // namespace openrac::taunter
