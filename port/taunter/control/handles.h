// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What two programs that play one game in step (openrac/in_step.h) have to agree on about its sounds: the
// handles the game holds and those it gets next, and the groups' volumes. A bank is named by its file's
// checksum, since the other program has read the same file. And a checksum of all that plays: the same bytes in
// two programs mean the same answers from there on. Little endian, as every computer the port runs on.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "taunter/api/types.h"

namespace openrac::taunter {

// A checksum (FNV-1a), of bytes or of whole numbers. A value type.
class Checksum {
public:
    // Goes on with `value`.
    void add(std::uint64_t value) noexcept { m_sum = (m_sum ^ value) * 0x100'0000'01B3u; }

    // Returns that of what was added.
    [[nodiscard]] std::uint64_t value() const noexcept { return m_sum; }

private:
    std::uint64_t m_sum = 0xCBF2'9CE4'8422'2325u;  // Its start.
};

// One loaded bank.
struct BankHandle {
    std::uint32_t handle = 0;  // The game's handle for it; not 0.
    std::uint32_t size = 0;    // Its file's bytes.
    std::uint64_t sum = 0;     // Their checksum().
};

// The handles of a program.
struct Handles {
    std::uint32_t next_bank = 1;                              // The handle the next bank gets.
    std::uint32_t next_sound = 1;                             // The handle the next sound gets.
    std::uint32_t next_stream = 1;                            // The number the next recording gets.
    std::uint64_t playing = 0;                                // The checksum of what plays.
    std::array<std::int32_t, kVolumeGroups> group_volumes{};  // By group; 0x400 is full.
    std::vector<BankHandle> banks;                            // By handle, each one once.
};

// Returns the checksum of a bank's file.
std::uint64_t checksum(std::span<const std::uint8_t> file) noexcept;

// Writes `handles` to `output`. Returns the bytes written, or 0 when there is no room for them.
std::size_t write_handles(const Handles& handles, std::span<std::uint8_t> output);

// Reads the handles at `input`. Returns nothing when it is damaged, or none.
std::optional<Handles> read_handles(std::span<const std::uint8_t> input);

}  // namespace openrac::taunter
