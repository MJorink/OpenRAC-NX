// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The decoded frames of a recording on their way from the worker that decodes it to the mixer: a
// second and a half of them, used in turn, however long the recording is.

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "taunter/control/spsc_queue.h"

namespace openrac::taunter {

// The frames a ring holds: 1.5 s at 44.1 kHz. START VALUE; a power of two, so that the remainder is
// cheap.
constexpr std::int64_t kRingLength = 65'536;

// A ring of 16-bit frames in 1 or 2 channels, one thread writing and one reading. Frames are counted
// from the first one ever written.
//
// Neither copyable nor movable. It takes its memory when it is made; after that nothing locks,
// waits, allocates or frees.
class FrameRing {
public:
    // A ring for frames of up to `channels` channels.
    explicit FrameRing(int channels)
        : m_samples(static_cast<std::size_t>(kRingLength) * static_cast<std::size_t>(channels)),
          m_width(static_cast<std::size_t>(channels)) {}

    // ---- The writer's ----

    // Returns how many frames there is room for.
    [[nodiscard]] std::int64_t room() const noexcept {
        return kRingLength
               - (m_written.load(std::memory_order_relaxed)
                  - m_read.load(std::memory_order_acquire));
    }

    // Writes `frames`, in the ring's channels, for which there is room.
    void write(std::span<const std::int16_t> frames) noexcept {
        const std::int64_t written = m_written.load(std::memory_order_relaxed);
        const auto count = static_cast<std::int64_t>(frames.size() / m_width);

        // In two pieces where the ring starts again.
        for (std::int64_t done = 0; done < count;) {
            const std::int64_t at = (written + done) % kRingLength;
            const std::int64_t piece = std::min(count - done, kRingLength - at);

            std::copy_n(
                frames.data() + static_cast<std::size_t>(done) * m_width,
                static_cast<std::size_t>(piece) * m_width,
                m_samples.data() + static_cast<std::size_t>(at) * m_width
            );
            done += piece;
        }

        // After the frames: the reader that sees the count sees them.
        m_written.store(written + count, std::memory_order_release);
    }

    // ---- The reader's ----

    // Returns how many frames were written since the start. Either thread.
    [[nodiscard]] std::int64_t written() const noexcept {
        return m_written.load(std::memory_order_acquire);
    }

    // Copies `count` frames from number `from` on to `out`, as stereo: a mono ring's to both sides.
    // They are written, and were not let go. Reading does not let them go.
    void copy(std::int64_t from, std::int64_t count, std::int16_t* out) const noexcept {
        // Frame by frame: a few dozen at a time.
        for (std::int64_t n = 0; n < count; ++n) {
            const std::int16_t* const frame =
                &m_samples[static_cast<std::size_t>((from + n) % kRingLength) * m_width];

            out[n * 2] = frame[0];
            out[n * 2 + 1] = frame[m_width - 1];
        }
    }

    // Lets the frames before number `to` go: the writer may write over them.
    void let_go(std::int64_t to) noexcept {
        // After they were read.
        m_read.store(to, std::memory_order_release);
    }

    // Returns the ring's channels.
    [[nodiscard]] int channels() const noexcept { return static_cast<int>(m_width); }

private:
    std::vector<std::int16_t> m_samples;                         // The frames, interleaved.
    std::size_t m_width;                                         // The channels.
    alignas(kCacheLine) std::atomic<std::int64_t> m_written{0};  // Stored by the writer only.
    alignas(kCacheLine) std::atomic<std::int64_t> m_read{0};     // Stored by the reader only.
};

}  // namespace openrac::taunter
