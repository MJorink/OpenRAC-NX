// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frames mixed ahead of the device: one thread writes them, one reads, and neither waits. They are
// counted as the engine counts its mix, so a frame has one number from its mixing to the speaker.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/spatial/layout.h"

namespace openrac::taunter {

// A ring of interleaved frames, each with room for as many samples as any layout has. Neither copyable nor movable. Nothing here locks, waits, allocates
// or frees.
class OutputRing {
public:
    // The frames it holds at most: a third of a second.
    static constexpr std::int64_t kRoom = 16'384;

    // Begins at frame `frame`, empty. Before either thread uses it.
    void begin_at(std::int64_t frame) noexcept {
        m_written.store(frame, std::memory_order_relaxed);
        m_read.store(frame, std::memory_order_relaxed);
    }

    // The writer's: adds `frames`, `channels` samples each. Returns false, adding nothing, when they do not fit.
    bool write(std::span<const float> frames, std::size_t channels = 2) noexcept {
        const std::int64_t written = m_written.load(std::memory_order_relaxed);
        const auto count = static_cast<std::int64_t>(frames.size() / channels);

        // The reader may free room meanwhile.
        if (written + count - m_read.load(std::memory_order_acquire) > kRoom) {
            return false;
        }

        // Frame by frame, silence where it has no sample.
        for (std::int64_t n = 0; n < count; ++n) {
            Frame& frame = m_frames[static_cast<std::size_t>((written + n) % kRoom)];

            frame = {};
            std::copy_n(
                frames.begin() + n * static_cast<std::ptrdiff_t>(channels), channels, frame.begin()
            );
        }

        m_written.store(written + count, std::memory_order_release);

        return true;
    }

    // The reader's: takes the first `channels` samples of the next frames into `out`, no more than there are
    // ready().
    void read(std::span<float> out, std::size_t channels = 2) noexcept {
        const std::int64_t at = m_read.load(std::memory_order_relaxed);
        const auto count = static_cast<std::int64_t>(out.size() / channels);

        for (std::int64_t n = 0; n < count; ++n) {
            const Frame& frame = m_frames[static_cast<std::size_t>((at + n) % kRoom)];

            std::copy_n(
                frame.begin(), channels, out.begin() + n * static_cast<std::ptrdiff_t>(channels)
            );
        }

        m_read.store(at + count, std::memory_order_release);
    }

    // The reader's: leaves out every frame before `frame`, as far as they are written.
    void skip_to(std::int64_t frame) noexcept {
        const std::int64_t at = m_read.load(std::memory_order_relaxed);

        m_read.store(std::clamp(frame, at, written()), std::memory_order_release);
    }

    // Returns the frame that is written next, and the one that is read next. Any thread.
    [[nodiscard]] std::int64_t written() const noexcept {
        return m_written.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::int64_t read_to() const noexcept {
        return m_read.load(std::memory_order_acquire);
    }

    // Returns how many frames there are to read. Any thread.
    [[nodiscard]] std::int64_t ready() const noexcept {
        const std::int64_t read = read_to();

        return written() - read;
    }

private:
    using Frame = std::array<float, kMostChannels>;

    std::array<Frame, static_cast<std::size_t>(kRoom)> m_frames{};  // Used in turn.
    alignas(64) std::atomic<std::int64_t> m_written{0};             // The writer stores it.
    alignas(64) std::atomic<std::int64_t> m_read{0};                // The reader stores it.
};

}  // namespace openrac::taunter
