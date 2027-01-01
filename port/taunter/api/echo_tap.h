// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the loudspeakers are given, for whoever takes the echo out of a microphone's sound: the mix as the device
// gets it, the voices included, with the frame each piece began at. Nobody does yet (docs/taunter/PROGRESS.md).

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/api/capture.h"

namespace openrac::taunter {

// The tap. put() is the rendering thread's, the rest one other thread's. Neither copyable nor movable. Nothing here
// locks, waits, allocates or frees.
class EchoTap {
public:
    // Begins to listen, or ends it: nothing is copied while nobody does.
    void listen(bool on) noexcept { m_on.store(on, std::memory_order_relaxed); }

    // Adds `mix`, frames of `channels` samples, as their mean. `end` is the engine's frame after the last. What
    // there is no room for is left out.
    void put(std::span<const float> mix, std::size_t channels, std::int64_t end) noexcept {
        // As nearly always.
        if (!m_on.load(std::memory_order_relaxed)) {
            return;
        }

        std::array<float, 256> part{};
        const std::size_t frames = mix.size() / channels;

        // Piece by piece.
        for (std::size_t at = 0; at < frames;) {
            const std::size_t count = std::min(part.size(), frames - at);

            for (std::size_t n = 0; n < count; ++n) {
                float sum = 0.0f;

                // Every loudspeaker is as near to the microphone as the next, as far as we know.
                for (std::size_t c = 0; c < channels; ++c) {
                    sum += mix[(at + n) * channels + c];
                }

                part[n] = sum / static_cast<float>(channels);
            }

            // The reader is late: the frames it gets still say where they are, by m_end.
            if (!m_ring.push(std::span(part).first(count))) {
                return;
            }

            at += count;
            m_end.store(end - static_cast<std::int64_t>(frames - at), std::memory_order_release);
        }
    }

    // Takes the next frames into `out`, mono. Returns how many.
    std::size_t take(std::span<float> out) { return m_ring.pop(out); }

    // Returns the engine's frame after the last that was put.
    [[nodiscard]] std::int64_t end() const noexcept {
        return m_end.load(std::memory_order_acquire);
    }

    // Returns how many wait.
    [[nodiscard]] std::size_t ready() const { return m_ring.available(); }

private:
    SampleRing<9'600> m_ring;            // A fifth of a second.
    std::atomic<std::int64_t> m_end{0};  // end()'s. Atomic, as the next.
    std::atomic<bool> m_on{false};       // listen()'s.
};

}  // namespace openrac::taunter
