// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Distant echo: a big blast far away is heard late, as sound travels, and soft. It is the game's own sound, moved:
// what it would be now goes through a low-pass into a ring, as far ahead as the blast was away when it began. All
// blasts share the ring.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "taunter/dsp/biquad.h"
#include "taunter/effects/effect.h"

namespace openrac::taunter {

// The effect. An amount of 1 is as far as it goes. START VALUES, but for the speed of sound.
class DistantEffect final : public Effect {
public:
    // From here on a blast is far, and this far it is as late and as soft as it gets, in the game's units, about a
    // metre each. The games let nearly every sound die away by 64 units, and none is heard past 128.
    static constexpr float kNear = 25.0f;
    static constexpr float kFar = 100.0f;

    void prepare(const EffectContext& context) override {
        m_channels.resize(context.channels);
        m_ring.resize(kRing * 2);
    }

    void start(std::size_t channel) noexcept override { m_channels[channel].fresh = true; }

    void process(const EffectBlock& block) noexcept override {
        Channel& channel = m_channels[block.channel];

        // How far it is counts when it begins: later it only sounds as if it flew.
        if (channel.fresh) {
            begin(channel, block.amount);
        }

        if (channel.late == 0) {
            return;
        }

        const std::size_t frames = block.samples.size() / 2;
        // Turned off, or near by now: it is itself again from here on.
        const bool back = block.amount == 0.0f;
        const float step = block.last || back ? 1.0f / static_cast<float>(frames) : 0.0f;
        std::array<float, kMostEffectFrames * 2> changed;
        const std::span<float> soft = std::span(changed).first(block.samples.size());
        std::size_t at = (m_at + channel.late) % kRing * 2;
        float level = 1.0f;

        std::ranges::copy(block.samples, soft.begin());
        channel.low.run(soft);

        // Into the ring, and out of what is heard now.
        for (std::size_t n = 0; n < soft.size(); n += 2) {
            m_ring[at] += soft[n] * channel.gain * level;
            m_ring[at + 1] += soft[n + 1] * channel.gain * level;
            at = at + 2 == m_ring.size() ? 0 : at + 2;
            block.samples[n] *= back ? 1.0f - level : 0.0f;
            block.samples[n + 1] *= back ? 1.0f - level : 0.0f;
            level -= step;
        }

        m_left = std::max(m_left, channel.late + frames);
        channel.late = back ? 0 : channel.late;
    }

    void finish(std::span<float> out) noexcept override {
        for (std::size_t n = 0; m_left > 0 && n < out.size(); n += 2) {
            out[n] += m_ring[m_at * 2];
            out[n + 1] += m_ring[m_at * 2 + 1];
            m_ring[m_at * 2] = 0.0f;
            m_ring[m_at * 2 + 1] = 0.0f;
            m_at = (m_at + 1) % kRing;
            --m_left;
        }
    }

    [[nodiscard]] bool resting() const noexcept override { return m_left == 0; }

private:
    // The ring, half a second long.
    static constexpr std::size_t kRing = 24'000;
    // How far sound comes in a second, in metres.
    static constexpr float kSpeed = 343.0f;

    // A sound.
    struct Channel {
        Biquad low{Pass::Low, 1'000.0f};  // What the way leaves of it.
        std::size_t late = 0;             // The frames it is late by; 0 for one that is as it was.
        float gain = 1.0f;                // How loud it is.
        bool fresh = true;                // Whether its first frames are still to come.
    };

    // Works out what a sound that is `far`, 0 to 1, becomes.
    static void begin(Channel& channel, float far) noexcept {
        channel.fresh = false;
        channel.late =
            static_cast<std::size_t>(std::clamp(far, 0.0f, 1.0f) * kFar / kSpeed * 48'000.0f);
        channel.gain = 1.0f - 0.4f * far;
        // From 4 kHz down to 700 Hz.
        channel.low = Biquad(Pass::Low, 4'000.0f * std::pow(0.175f, far));
    }

    std::vector<Channel> m_channels;  // By number.
    std::vector<float> m_ring;        // What is still to come, interleaved stereo.
    std::size_t m_at = 0;             // The frame of it that is heard next.
    std::size_t m_left = 0;           // The frames until all of it was.
};

// Its row.
constexpr EffectRow kDistant{
    .info =
        {.name = "distant_echo",
         .label = "Far blasts",
         .help = "Big blasts far away arrive late and soft.",
         .needs = kNeedsPlaces | kNeedsBlasts,
         .mod_number = 2},
    .make = []() -> std::unique_ptr<Effect> { return std::make_unique<DistantEffect>(); },
    .place = EffectPlace::Sounds,
    .amount =
        [](const SoundFacts& facts) noexcept {
            const auto& [right, up, front] = facts.spot.direction;
            const float distance = std::sqrt(right * right + up * up + front * front);

            return facts.spot.blast > 0.0f && distance > DistantEffect::kNear
                       ? std::min(distance / DistantEffect::kFar, 1.0f)
                       : 0.0f;
        },
};

}  // namespace openrac::taunter
