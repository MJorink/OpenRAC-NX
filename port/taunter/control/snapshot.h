// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The sound's part of a save state: the banks loaded, the next handles and the groups' volumes. The
// form is version 1, which save states have had since before Taunter, so that old ones load: a header, then each
// bank's handle, size and file, in kSnapshotBytes with zeros after them. Little endian, as every
// computer the port runs on.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "taunter/api/types.h"

namespace openrac::taunter {

// One bank in a snapshot.
struct SnapshotBank {
    std::uint32_t handle = 0;            // The game's handle for it; not 0.
    std::span<const std::uint8_t> file;  // Its file. Owned by whoever made the snapshot.
};

// What a snapshot holds.
struct Snapshot {
    std::uint32_t next_bank = 1;                              // The handle the next bank gets.
    std::uint32_t next_sound = 1;                             // The handle the next sound gets.
    std::array<std::int32_t, kVolumeGroups> group_volumes{};  // By group; 0x400 is full.
    std::vector<SnapshotBank> banks;                          // By handle, each one once.
};

// Writes `snapshot` to `output`. Returns false when that is not kSnapshotBytes long, or too short for
// the banks.
bool write_snapshot(const Snapshot& snapshot, std::span<std::uint8_t> output);

// Reads the snapshot at `input`; its banks' files point into that. Returns nothing when it is damaged
// or no snapshot. The banks' files are not looked into.
std::optional<Snapshot> read_snapshot(std::span<const std::uint8_t> input);

}  // namespace openrac::taunter
