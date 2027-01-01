// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Sound that a game's ticks have mixed, for a device that asks at its own pace. Games in step must have the
// same answers from their sound engines, so there each tick mixes its own frames, on every computer alike.
// The ticks and the device have different clocks: the feed keeps a few ticks between them, and plays a hair
// faster or slower when they drift apart. A tick that is late is silence, one too many is left out, and
// neither clicks.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/output/ring.h"
#include "taunter/spatial/layout.h"

namespace openrac::taunter {

// The frames between the ticks and the device. Neither copyable nor movable. One thread pushes, one pulls;
// nothing here locks, waits, allocates or frees.
class TickFeed {
public:
    // What it gathers before it plays: 40 ms, two ticks and a half.
    static constexpr std::int64_t kStart = 1'920;
    // More than this ahead is left out: 120 ms.
    static constexpr std::int64_t kMost = 5'760;

    // The ticks': adds the frames of one, in `layout`. What does not fit is lost.
    void push(std::span<const float> frames, Layout layout) noexcept {
        m_ring.write(frames, channels_of(layout));
    }

    // The device's: fills `out`, in `layout`, with what is next.
    void pull(std::span<float> out, Layout layout) noexcept {
        const std::size_t channels = channels_of(layout);
        const auto frames = static_cast<std::int64_t>(out.size() / channels);

        // A block at a time, no longer than what is read for it may be.
        for (std::int64_t done = 0; done < frames;) {
            const std::int64_t now = std::min(frames - done, kBlock);

            pull_block(
                out.subspan(
                    static_cast<std::size_t>(done) * channels,
                    static_cast<std::size_t>(now) * channels
                ),
                channels,
                now
            );
            done += now;
        }
    }

private:
    static constexpr std::int64_t kBlock = 240;  // The most frames made at a time: 5 ms.
    static constexpr std::int64_t kFade = 48;    // From one sound to another: 1 ms.
    // How far the frames ahead may be from kStart, on average, before the pace changes: 10 ms.
    static constexpr double kSlack = 480.0;
    static constexpr double kAverage = 1.0 / 128.0;  // What a block adds to that average.

    using Frame = std::array<float, kMostChannels>;

    // Makes `frames` frames, kBlock at most.
    void pull_block(std::span<float> out, std::size_t channels, std::int64_t frames) noexcept {
        std::int64_t ready = m_ring.ready();

        // Too much came at once, after a hitch: the newest is played.
        if (ready > kMost) {
            m_ring.skip_to(m_ring.written() - kStart);
            ready = m_ring.ready();
            begin(ready);
        }

        // One frame more than it makes, for a faster pace.
        if (ready < (m_plays ? frames + 1 : kStart)) {
            m_plays = false;
            fade_out(out, channels, frames);
            return;
        }

        if (!m_plays) {
            m_plays = true;
            begin(ready);
        }

        m_ahead += (static_cast<double>(ready) - m_ahead) * kAverage;
        play(out, channels, frames, frames + pace());
    }

    // The next frame has nothing to do with the last one.
    void begin(std::int64_t ready) noexcept {
        m_from = m_last;
        m_fade = kFade;
        m_ahead = static_cast<double>(ready);
    }

    // Returns how many frames more than it makes a block reads.
    [[nodiscard]] std::int64_t pace() const noexcept {
        const double off = m_ahead - static_cast<double>(kStart);

        if (std::abs(off) <= kSlack) {
            return 0;
        }

        return off > 0.0 ? 1 : -1;
    }

    // Plays the next `read` frames of the ring as `frames`.
    void play(
        std::span<float> out, std::size_t channels, std::int64_t frames, std::int64_t read
    ) noexcept {
        const auto samples = static_cast<std::size_t>(read) * channels;

        m_ring.read(std::span(m_read).first(samples), channels);
        const Frame before = m_last;

        for (std::int64_t n = 0; n < frames; ++n) {
            // Where it is between the last block's last frame, 0, and this one's, `read`.
            const std::int64_t place = (n + 1) * read;
            const auto whole = static_cast<std::size_t>(place / frames);
            const float part = static_cast<float>(place % frames) / static_cast<float>(frames);
            const float old = static_cast<float>(m_fade) / static_cast<float>(kFade);

            for (std::size_t c = 0; c < channels; ++c) {
                const float left = whole == 0 ? before[c] : m_read[(whole - 1) * channels + c];
                // At a whole place there is nothing after it to read.
                const float right = part > 0.0f ? m_read[whole * channels + c] : left;
                const float value = left + (right - left) * part;

                m_last[c] = value + (m_from[c] - value) * old;
                out[static_cast<std::size_t>(n) * channels + c] = m_last[c];
            }

            m_fade = std::max<std::int64_t>(m_fade - 1, 0);
        }
    }

    // Goes from the last frame to silence.
    void fade_out(std::span<float> out, std::size_t channels, std::int64_t frames) noexcept {
        for (std::int64_t n = 0; n < frames; ++n) {
            for (std::size_t c = 0; c < channels; ++c) {
                m_last[c] *= kDecay;

                // Too small to hear, and slow to count with.
                if (std::abs(m_last[c]) < 1e-5f) {
                    m_last[c] = 0.0f;
                }

                out[static_cast<std::size_t>(n) * channels + c] = m_last[c];
            }
        }
    }

    static constexpr float kDecay = 0.9f;  // What is left of a frame in the next, in fade_out().

    OutputRing m_ring;  // The ticks' frames.
    // The puller's alone.
    std::array<float, static_cast<std::size_t>(kBlock + 1) * kMostChannels> m_read{};
    Frame m_last{};           // The last frame made.
    Frame m_from{};           // What the sound fades from.
    std::int64_t m_fade = 0;  // The frames of that left.
    double m_ahead = 0.0;     // The frames in the ring, averaged.
    bool m_plays = false;     // Not while it gathers.
};

}  // namespace openrac::taunter
