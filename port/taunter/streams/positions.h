// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How far each recording is, from the mixer, which knows, to the game's thread, which asks at any
// moment. The mixer never waits for a reader, and a reader never sees half of an answer.

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace openrac::taunter {

// The streams that play or wait at once. The busiest level has two (docs/taunter/GATE.md, Peaks); more
// come together only while no mixer plays them.
constexpr std::size_t kMostStreams = 64;

// Where one is.
struct StreamPosition {
    std::uint32_t stream = 0;  // Which: StartStream's number; 0 for none.
    std::uint32_t parts = 0;   // How many of the recordings put one after the other are over.
    double position = 0.0;     // Where it is in the one that plays, in that one's frames.
    // How much of its recordings it has played, in frames of 48 kHz at their own tempo.
    std::int64_t moved = 0;
    std::int64_t frame = 0;  // The mix's frame at which that was so.
    double tempo = 1.0;      // The tempo it played at last.
};

// One place for each. The mixer's thread writes, the game's reads.
class StreamPositions {
public:
    // Writes where the recording in place `slot` is.
    void write(std::size_t slot, const StreamPosition& position) noexcept {
        Place& place = m_places[slot];
        const std::uint32_t version = place.version.load(std::memory_order_relaxed);

        // Odd while it is written. The words are stored after that, and the even number after them.
        place.version.store(version + 1, std::memory_order_relaxed);
        place.which.store(
            std::uint64_t{position.stream} << 32 | position.parts, std::memory_order_release
        );
        place.position
            .store(std::bit_cast<std::uint64_t>(position.position), std::memory_order_release);
        place.moved.store(position.moved, std::memory_order_release);
        place.frame.store(position.frame, std::memory_order_release);
        place.tempo.store(position.tempo, std::memory_order_release);
        place.version.store(version + 2, std::memory_order_release);
    }

    // Returns where the recording in place `slot` was when it was last written.
    [[nodiscard]] StreamPosition read(std::size_t slot) const noexcept {
        const Place& place = m_places[slot];

        // Again when the mixer wrote it meanwhile, which takes it a few nanoseconds every 5 ms.
        while (true) {
            const std::uint32_t version = place.version.load(std::memory_order_acquire);
            const std::uint64_t which = place.which.load(std::memory_order_acquire);
            const std::uint64_t position = place.position.load(std::memory_order_acquire);
            const std::int64_t moved = place.moved.load(std::memory_order_acquire);
            const std::int64_t frame = place.frame.load(std::memory_order_acquire);
            const double tempo = place.tempo.load(std::memory_order_acquire);

            // Whole.
            if ((version & 1) == 0 && place.version.load(std::memory_order_relaxed) == version) {
                return {
                    .stream = static_cast<std::uint32_t>(which >> 32),
                    .parts = static_cast<std::uint32_t>(which),
                    .position = std::bit_cast<double>(position),
                    .moved = moved,
                    .frame = frame,
                    .tempo = tempo,
                };
            }
        }
    }

private:
    // One place: the answer in words, and a number that says whether they belong together.
    struct Place {
        std::atomic<std::uint32_t> version{0};   // Counts the writes, two each.
        std::atomic<std::uint64_t> which{0};     // The recording, and its parts below.
        std::atomic<std::uint64_t> position{0};  // The position's bits.
        std::atomic<std::int64_t> moved{0};      // How much it has played.
        std::atomic<std::int64_t> frame{0};      // The mix's frame.
        std::atomic<double> tempo{1.0};          // The tempo.
    };

    std::array<Place, kMostStreams> m_places;  // By the mixer's place.
};

}  // namespace openrac::taunter
