// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The one voice of the engine: a sample played at a speed, through an envelope, at a gain for each side.
// Bank sounds, and all that is the port's own, play on it.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/dsp/envelope.h"
#include "taunter/dsp/noise.h"
#include "taunter/dsp/resampler.h"
#include "taunter/dsp/sample.h"

namespace openrac::taunter {

// One voice. A value type; the mixer thread's. It never owns what it plays, so that nothing is freed
// when it ends; and once it has ended, by itself or not, it does not look at that again: from then on
// the sample may go.
class Voice {
public:
    // The fastest a voice plays: four times, as the console's processor does.
    static constexpr float kMostSpeed = 4.0f;
    // The same for the port's own sounds, for which a mod may ask for any: past four times its highest tones
    // come back as others.
    static constexpr float kMostPortSpeed = 64.0f;

    // Starts `sample` from its first frame at `speed` (1 is one of its frames for one of the output's),
    // with the attack of `envelope`, silent until it has a gain. Without a sample, or with an empty one,
    // it has ended at once.
    void start(const Sample* sample, float speed, const EnvelopeShape& envelope) noexcept;
    // Starts noise in place of a sample, which changes `speed` times a frame (dsp/noise.h).
    void start_noise(float speed, const EnvelopeShape& envelope) noexcept;
    // The same as the first without an envelope: at full level until it ends or is released.
    void start(const Sample* sample, float speed) noexcept;

    // Lets the envelope's release begin.
    void release() noexcept { m_envelope.release(); }

    // Ends it at once.
    void cut() noexcept;

    // Sets the gain of the left and the right side, 0 to 1. It gets there within `frames` frames; the
    // first one after a start is there at once.
    void set_gain(std::array<float, 2> gain, std::int32_t frames = 0) noexcept;
    // Has it come up from silence to its gain within `frames` frames from here.
    void fade_in(std::int32_t frames) noexcept;

    // Sets the speed, 0 to `most`. At 0 it holds its place and its envelope, silent.
    void set_speed(float speed, float most = kMostSpeed) noexcept;

    // Adds the next frames, read by `resampler`, to `out`, interleaved stereo, and the same to `send`,
    // which is as long, or empty for none; a mono sample to both sides. It may end on the way.
    void add_to(
        const Resampler& resampler, std::span<float> out, std::span<float> send = {}
    ) noexcept;

    // Returns whether anything of it is heard at this frame: it has begun, does not hold its place, and
    // has a gain.
    [[nodiscard]] bool audible() const noexcept {
        return active() && m_position > 0.0 && m_speed != 0.0f
               && (gain(0) > 0.0f || gain(1) > 0.0f);
    }

    // Returns the gain of the left and the right side now.
    [[nodiscard]] std::array<float, 2> gains() const noexcept { return {gain(0), gain(1)}; }

    // Returns whether it still plays, or holds its place.
    [[nodiscard]] bool active() const noexcept { return m_sample != nullptr || m_noisy; }

private:
    // Returns the gain of side `side` now.
    [[nodiscard]] float gain(std::size_t side) const noexcept {
        return m_gain[side] - m_step[side] * static_cast<float>(m_ramp);
    }

    // Puts `sample` in its place at its first frame. Returns false, the voice ended, when there is
    // nothing to play.
    bool take(const Sample* sample, float speed) noexcept;
    // Begins from its first frame, silent.
    void begin(float speed) noexcept;
    // add_to()'s for noise.
    void add_noise(std::span<float> out, std::span<float> send) noexcept;
    // Adds `frames`, in the sample's channels, to `out` and `send`, through the envelope and the gain.
    // Returns false, the voice ended, when the envelope is over on the way.
    bool shape(std::span<const float> frames, std::span<float> out, std::span<float> send) noexcept;

    const Sample* m_sample =
        nullptr;           // What it plays; null when it has ended, or plays noise. Never its own.
    bool m_noisy = false;  // True while it plays noise.
    Noise m_noise;         // That.
    Envelope m_envelope;   // How loud, over time.
    double m_position = 0.0;        // Where it is, in frames of the sample.
    float m_speed = 0.0f;           // The frames of the sample for one of the output.
    std::array<float, 2> m_gain{};  // Left and right, once m_ramp is 0.
    std::array<float, 2> m_step{};  // How much they change a frame until then.
    std::int32_t m_ramp = 0;        // The frames until then.
};

}  // namespace openrac::taunter
