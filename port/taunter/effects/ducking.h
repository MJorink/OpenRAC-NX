// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Ducking: the music makes way for what is said, the game's alerts among it, which are recordings of speech too. Where the
// console's library does that by itself, for rac2's and rac3's messages (sequencer/duckers.h), this adds nothing: the music
// is as far down as whichever of the two has it lower. What is left to it are the scenes, and all of rac1.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/dsp/ramp.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// The effect. It has one channel, the music. START VALUES, as every number here.
class DuckingEffect final : public Effect {
public:
    void prepare(const EffectContext& /*context*/) override {}

    void start(std::size_t /*channel*/) noexcept override {
        m_level = Ramp();
        m_hold = 0;
    }

    void process(const EffectBlock& block) noexcept override {
        const auto frames = static_cast<std::int32_t>(block.samples.size() / 2);

        // A pause between two words is none.
        m_hold = speaks(block.speech) ? kHold : m_hold - frames;
        const float wanted = m_hold > 0 ? 1.0f - (1.0f - kDown) * block.amount : 1.0f;

        if (m_level.target() != wanted) {
            m_level.go_to(wanted, wanted < m_level.now() ? kAttack : kRelease);
        }

        // As loud as it was.
        if (m_level.still() && m_level.now() == 1.0f) {
            return;
        }

        const float step = (block.down[1] - block.down[0]) / static_cast<float>(frames);
        float down = block.down[0];

        for (std::size_t n = 0; n < block.samples.size(); n += 2, down += step) {
            const float level = m_level.next();
            // The rest of the way to `level`, or none.
            const float left = level < down ? level / down : 1.0f;

            block.samples[n] *= left;
            block.samples[n + 1] *= left;
        }
    }

private:
    static constexpr float kDown = 0.4f;              // 8 dB down.
    static constexpr float kQuiet = 0.01f;            // What is not speech: 40 dB under full scale.
    static constexpr std::int32_t kAttack = 4'800;    // 100 ms,
    static constexpr std::int32_t kHold = 24'000;     // half a second,
    static constexpr std::int32_t kRelease = 38'400;  // 800 ms.

    // Returns whether anything is said in `frames`.
    static bool speaks(std::span<const float> frames) noexcept {
        float sum = 0.0f;

        for (const float sample : frames) {
            sum += sample * sample;
        }

        return sum > kQuiet * kQuiet * static_cast<float>(frames.size());
    }

    Ramp m_level;             // What is left of the music.
    std::int32_t m_hold = 0;  // The frames it stays down for.
};

// Its row.
constexpr EffectRow kDucking{
    .info =
        {.name = "ducking",
         .label = "Quieter music under speech",
         .help = "The music makes way while somebody speaks.",
         .affects_fairness = false},
    .make = []() -> std::unique_ptr<Effect> { return std::make_unique<DuckingEffect>(); },
    .place = EffectPlace::Music,
    .amount = [](const SoundFacts& /*facts*/) noexcept { return 1.0f; },
};

}  // namespace openrac::taunter
