// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A disc in memory with recordings on it, for the tests that make an engine themselves: its Host reads
// it, slowly or not at all when a test says so.

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include "taunter/api/types.h"
#include "taunter/formats/adpcm.h"

namespace openrac::test {

// The disc's bytes. One for the program, since a Host is plain functions. Written before an engine reads.
inline std::vector<std::uint8_t> disc_bytes;
// While true, a read on another thread than the one that made the disc waits.
inline std::atomic<bool> disc_waits{false};
// The thread that never waits.
inline std::thread::id disc_owner = std::this_thread::get_id();

// Returns the program around an engine that reads this disc. There are no mods.
inline taunter::Host disc_host() {
    return {
        .disc_available = [] { return true; },
        .read_disc =
            [](std::uint64_t at, void* dst, std::size_t size) {
                // Until the test lets go.
                while (disc_waits.load() && std::this_thread::get_id() != disc_owner) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }

                // Past its end there is nothing.
                if (at + size > disc_bytes.size()) {
                    return false;
                }

                std::memcpy(dst, disc_bytes.data() + at, size);

                return true;
            },
        .read_disc_some = [](std::uint64_t, void*, std::size_t) { return std::size_t{0}; },
        .mods_dir = []() -> const char* { return nullptr; },
        .mods_generation = [] { return 0u; },
    };
}

// Puts a VAG file of `body` (whole ADPCM frames) at `rate` on the disc. Returns its sector.
inline std::uint32_t put_vag(std::span<const std::uint8_t> body, std::uint32_t rate) {
    constexpr std::size_t kSector = 2048;
    // Sector 0 is no recording.
    const std::size_t sector = std::max<std::size_t>(disc_bytes.size() / kSector, 1);
    std::vector<std::uint8_t> file(0x30);

    const auto put = [&](std::size_t at, std::uint32_t number) {
        // The highest byte first.
        for (std::size_t n = 0; n < 4; ++n) {
            file[at + n] = static_cast<std::uint8_t>(number >> (24 - 8 * n));
        }
    };

    std::memcpy(file.data(), "VAGp", 4);
    put(0x04, 0x20);
    put(0x0C, static_cast<std::uint32_t>(body.size()));
    put(0x10, rate);
    file.insert(file.end(), body.begin(), body.end());
    disc_bytes.resize(sector * kSector);
    disc_bytes.insert(disc_bytes.end(), file.begin(), file.end());
    disc_bytes.resize((disc_bytes.size() + kSector - 1) / kSector * kSector);

    return static_cast<std::uint32_t>(sector);
}

// Returns `blocks` ADPCM frames of noise, whose every sample depends on those before it.
inline std::vector<std::uint8_t> noise_blocks(std::size_t blocks, std::mt19937& random) {
    std::vector<std::uint8_t> body(blocks * assets::kAdpcmFrameBytes);

    // Any numbers, behind a filter and a shift there are.
    for (std::size_t n = 0; n < body.size(); ++n) {
        body[n] = static_cast<std::uint8_t>(random());

        if (n % assets::kAdpcmFrameBytes == 0) {
            body[n] = static_cast<std::uint8_t>((random() % 5) << 4 | (4 + random() % 9));
        }
    }

    return body;
}

}  // namespace openrac::test
