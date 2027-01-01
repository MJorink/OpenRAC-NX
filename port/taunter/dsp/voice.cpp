// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How a voice plays (voice.h).

#include "taunter/dsp/voice.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

namespace openrac::taunter {

void Voice::start(const Sample* sample, float speed, const EnvelopeShape& envelope) noexcept {
    // Without a sample there is no envelope to run.
    if (take(sample, speed)) {
        m_envelope.start(envelope);
    }
}

void Voice::start(const Sample* sample, float speed) noexcept {
    // The same.
    if (take(sample, speed)) {
        m_envelope.hold_full();
    }
}

void Voice::start_noise(float speed, const EnvelopeShape& envelope) noexcept {
    m_sample = nullptr;
    m_noisy = true;
    m_noise = {};
    begin(speed);
    m_envelope.start(envelope);
}

bool Voice::take(const Sample* sample, float speed) noexcept {
    // Nothing to play.
    if (sample == nullptr || sample->size() == 0) {
        cut();
        return false;
    }

    m_sample = sample;
    m_noisy = false;
    begin(speed);

    return true;
}

void Voice::begin(float speed) noexcept {
    m_position = 0.0;
    m_gain = {};
    m_ramp = 0;
    set_speed(speed);
}

void Voice::cut() noexcept {
    m_envelope.stop();
    m_sample = nullptr;
    m_noisy = false;
}

void Voice::set_gain(std::array<float, 2> gain, std::int32_t frames) noexcept {
    // Until its first frame a sound just has its gain: a start is never softened, and one that is set silent at once is
    // not heard. Later, one that is there already has nowhere to go.
    const bool at_once = m_position == 0.0 || (m_ramp == 0 && gain == m_gain);
    const std::int32_t ramp = at_once ? 0 : frames;

    // From where it is now.
    for (std::size_t side = 0; side < 2; ++side) {
        const float now = this->gain(side);

        m_step[side] = ramp > 0 ? (gain[side] - now) / static_cast<float>(ramp) : 0.0f;
    }

    m_gain = gain;
    m_ramp = ramp;
}

void Voice::fade_in(std::int32_t frames) noexcept {
    m_step = {m_gain[0] / static_cast<float>(frames), m_gain[1] / static_cast<float>(frames)};
    m_ramp = frames;
}

void Voice::set_speed(float speed, float most) noexcept {
    m_speed = std::clamp(speed, 0.0f, most);
}

void Voice::add_to(
    const Resampler& resampler, std::span<float> out, std::span<float> send
) noexcept {
    // A voice that has ended adds nothing; one that is held neither, and does not move.
    if (!active() || m_speed == 0.0f) {
        return;
    }

    if (m_noisy) {
        add_noise(out, send);
        return;
    }

    // So many frames of the sample at a time.
    constexpr std::size_t kFrames = 64;
    std::array<float, kFrames * 2> read;
    const auto channels = static_cast<std::size_t>(m_sample->channels());
    const double end = resampler.end(*m_sample);
    const std::size_t frames = out.size() / 2;

    // To the end of `out` or its own.
    for (std::size_t done = 0; done < frames;) {
        const std::size_t room = std::min(kFrames, frames - done);
        const std::size_t count =
            resampler.read(*m_sample, m_position, m_speed, std::span(read).first(room * channels));

        // Released, or faded, to silence.
        if (!shape(
                std::span(read).first(count * channels),
                out.subspan(done * 2),
                send.empty() ? send : send.subspan(done * 2)
            )) {
            return;
        }

        done += count;

        // Within the sample.
        if (m_position < end) {
            continue;
        }

        // Its last frame was the last: the sample is not looked at again.
        if (!m_sample->looped()) {
            cut();
            return;
        }

        m_position = resampler.wrap(*m_sample, m_position);
    }
}

void Voice::add_noise(std::span<float> out, std::span<float> send) noexcept {
    constexpr std::size_t kFrames = 64;
    std::array<float, kFrames> made;

    // So many frames at a time.
    for (std::size_t done = 0; done < out.size() / 2;) {
        const std::size_t count = std::min(kFrames, out.size() / 2 - done);

        for (float& sample : std::span(made).first(count)) {
            sample = m_noise.next(m_speed);
        }

        // Released, or faded, to silence.
        if (!shape(
                std::span(made).first(count),
                out.subspan(done * 2),
                send.empty() ? send : send.subspan(done * 2)
            )) {
            return;
        }

        done += count;
        // Only that it has begun.
        m_position += static_cast<double>(count);
    }
}

bool Voice::shape(
    std::span<const float> frames, std::span<float> out, std::span<float> send
) noexcept {
    // Noise is mono.
    const auto channels = static_cast<std::size_t>(m_sample != nullptr ? m_sample->channels() : 1);
    const std::size_t count = frames.size() / channels;
    // The right side's number of a frame.
    const std::size_t right_at = channels - 1;
    // Copies, which the compiler knows the mix does not lie over.
    const std::array<float, 2> gain = m_gain;
    const std::array<float, 2> step = m_step;
    Envelope envelope = m_envelope;
    std::int32_t ramp = m_ramp;

    // Frame by frame.
    for (std::size_t n = 0; n < count; ++n) {
        const float level = envelope.level();
        float left = frames[n * channels] * level;
        float right = frames[n * channels + right_at] * level;

        // On its way to its gain, or there.
        if (ramp > 0) {
            left *= gain[0] - step[0] * static_cast<float>(ramp);
            right *= gain[1] - step[1] * static_cast<float>(ramp);
            --ramp;
        } else {
            left *= gain[0];
            right *= gain[1];
        }

        out[n * 2] += left;
        out[n * 2 + 1] += right;

        // What the reverb gets is what is heard, its gain included.
        if (!send.empty()) {
            send[n * 2] += left;
            send[n * 2 + 1] += right;
        }

        envelope.advance();

        // It has ended.
        if (envelope.over()) {
            cut();
            return false;
        }
    }

    m_envelope = envelope;
    m_ramp = ramp;

    return true;
}

}  // namespace openrac::taunter
