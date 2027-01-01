// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The end of the mix (master.h).

#include "taunter/mix/master.h"

#include <algorithm>
#include <cstddef>
#include <numbers>

#include "taunter/spatial/layout.h"

namespace openrac::taunter {
namespace {

// Has `ramp` go to `volume` when that is new.
void aim(Ramp& ramp, float volume) noexcept {
    if (ramp.target() != volume) {
        ramp.go_to(volume, kPauseFade);
    }
}

// Returns whether `ramp` leaves everything as it is.
bool whole(const Ramp& ramp) noexcept {
    return ramp.still() && ramp.now() == 1.0f;
}

// Writes `mix`, `channels` samples a frame, to `stereo`: the front as it is, the centre and the others 3 dB down on their
// side.
void fold(std::span<const float> mix, std::size_t channels, std::span<float> stereo) noexcept {
    constexpr float kDown = std::numbers::sqrt2_v<float> / 2.0f;
    constexpr std::size_t kCentre = 2;
    constexpr std::size_t kFirstBack = 4;

    if (channels == 2) {
        std::ranges::copy(mix, stereo.begin());
        return;
    }

    for (std::size_t n = 0; n < stereo.size() / 2; ++n) {
        const std::span<const float> frame = mix.subspan(n * channels, channels);

        for (std::size_t side = 0; side < 2; ++side) {
            float sample = frame[side] + frame[kCentre] * kDown;

            // Left and right in turn. The low frequencies' is silent.
            for (std::size_t c = kFirstBack + side; c < channels; c += 2) {
                sample += frame[c] * kDown;
            }

            stereo[n * 2 + side] = sample;
        }
    }
}

}  // namespace

void Master::turn_down(std::span<float> mix, float volume, std::size_t channels) noexcept {
    aim(m_volume, volume);

    // Not at all.
    if (whole(m_volume)) {
        return;
    }

    // Frame by frame.
    for (std::size_t n = 0; n + channels <= mix.size(); n += channels) {
        const float level = m_volume.next();

        for (float& sample : mix.subspan(n, channels)) {
            sample *= level;
        }
    }
}

void Master::finish(
    Engine& engine, std::span<float> mix, float volume, std::span<float> recorded, Layout layout
) noexcept {
    const std::size_t channels = channels_of(layout);

    // Before the limiter, so that a quieter output is never limited.
    turn_down(mix, volume, channels);

    // Before the voices, which it never has.
    if (!recorded.empty()) {
        fold(mix, channels, recorded);
        m_dumped.process(recorded);
    }

    engine.add_chat(mix, volume, layout);
    m_heard.process(mix, channels);
    m_echo.put(mix, channels, engine.next_frame());
}

}  // namespace openrac::taunter
