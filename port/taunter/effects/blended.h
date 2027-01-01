// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the effects that are a filter have in common: each channel has a filter of its own, and as much of what
// comes of it as the effect's amount says, which gets there without a step.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "taunter/dsp/biquad.h"
#include "taunter/dsp/ramp.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// An effect by `Filter`, which has run(), for some frames of interleaved stereo, and clear().
template <typename Filter>
class BlendedEffect : public Effect {
public:
    void prepare(const EffectContext& context) override { m_channels.resize(context.channels); }

    void start(std::size_t channel) noexcept override { m_channels[channel].fresh = true; }

    void process(const EffectBlock& block) noexcept override {
        Channel& channel = m_channels[block.channel];

        aim(channel, block.amount);

        // It is as it was.
        if (channel.level.still() && channel.level.now() == 0.0f) {
            // Once, so that it begins afresh.
            if (!channel.clean) {
                channel.filter.clear();
                channel.clean = true;
            }

            return;
        }

        std::array<float, kMostEffectFrames * 2> samples;
        const std::span<float> changed = std::span(samples).first(block.samples.size());

        channel.clean = false;
        std::ranges::copy(block.samples, changed.begin());
        channel.filter.run(changed);

        for (std::size_t n = 0; n < changed.size(); n += 2) {
            const float level = channel.level.next();

            block.samples[n] += (changed[n] - block.samples[n]) * level;
            block.samples[n + 1] += (changed[n + 1] - block.samples[n + 1]) * level;
        }
    }

private:
    // How long the way to another amount takes: a tenth of a second (the plan's).
    static constexpr std::int32_t kEase = 4'800;

    // A channel.
    struct Channel {
        Filter filter;      // Its own.
        Ramp level{0.0f};   // The amount, on its way.
        bool fresh = true;  // Whether its first frames are still to come.
        bool clean = true;  // Whether the filter remembers nothing.
    };

    // Has `channel` go for `amount`; one that begins has it at once.
    static void aim(Channel& channel, float amount) noexcept {
        if (channel.fresh) {
            channel.fresh = false;
            channel.clean = false;
            channel.filter.clear();
            channel.level = Ramp(amount);
        } else if (channel.level.target() != amount) {
            channel.level.go_to(amount, kEase);
        }
    }

    std::vector<Channel> m_channels;  // By number.
};

// What dulls a sound: `Hertz` is where its highs begin to go, `Left` what stays of all the rest, in percent.
template <int Hertz, int Left = 100>
class DullFilter {
public:
    // Changes the next frames.
    void run(std::span<float> frames) noexcept {
        m_low.run(frames);

        for (float& sample : frames) {
            sample *= static_cast<float>(Left) / 100.0f;
        }
    }

    // Forgets what it heard.
    void clear() noexcept { m_low.clear(); }

private:
    Biquad m_low{Pass::Low, static_cast<float>(Hertz)};  // What lets the lows through.
};

}  // namespace openrac::taunter
