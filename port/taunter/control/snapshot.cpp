// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Writes and reads the form snapshot.h describes.

#include "taunter/control/snapshot.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "common/log.h"

namespace openrac::taunter {
namespace {

// What every snapshot begins with, and the one version there is.
constexpr std::array<char, 8> kTag{'O', 'R', 'A', 'C', 'S', 'N', 'D', '1'};
constexpr std::uint32_t kVersion = 1;

// The head of the file.
struct Head {
    std::array<char, 8> tag{};     // kTag.
    std::uint32_t version = 0;     // kVersion.
    std::uint32_t used = 0;        // The bytes in use, this head included.
    std::uint32_t bank_count = 0;  // The banks that follow.
    std::uint32_t next_bank = 0;   // Snapshot::next_bank.
    std::uint32_t next_sound = 0;  // Snapshot::next_sound.
    std::array<std::int32_t, kVolumeGroups> group_volumes{};  // Snapshot::group_volumes.
};

// The head of one bank; its file follows.
struct BankHead {
    std::uint32_t handle = 0;  // SnapshotBank::handle.
    std::uint32_t size = 0;    // The file's bytes.
};

static_assert(sizeof(Head) == 92 && sizeof(BankHead) == 8);

}  // namespace

bool write_snapshot(const Snapshot& snapshot, std::span<std::uint8_t> output) {
    // One fixed size; any other buffer is the caller's mistake.
    if (output.data() == nullptr || output.size() != kSnapshotBytes) {
        return false;
    }

    std::ranges::fill(output, std::uint8_t{0});
    std::size_t at = sizeof(Head);

    // Each bank: its head, then its file.
    for (const SnapshotBank& bank : snapshot.banks) {
        // A bank that does not fit in what is left fails the whole.
        if (output.size() - at < sizeof(BankHead) + bank.file.size()) {
            log::warn("sound: the banks do not fit in a save state");
            return false;
        }

        const BankHead head{bank.handle, static_cast<std::uint32_t>(bank.file.size())};

        std::memcpy(&output[at], &head, sizeof head);
        at += sizeof head;
        std::ranges::copy(bank.file, output.begin() + static_cast<std::ptrdiff_t>(at));
        at += bank.file.size();
    }

    const Head head{
        .tag = kTag,
        .version = kVersion,
        .used = static_cast<std::uint32_t>(at),
        .bank_count = static_cast<std::uint32_t>(snapshot.banks.size()),
        .next_bank = snapshot.next_bank,
        .next_sound = snapshot.next_sound,
        .group_volumes = snapshot.group_volumes,
    };

    std::memcpy(output.data(), &head, sizeof head);

    return true;
}

std::optional<Snapshot> read_snapshot(std::span<const std::uint8_t> input) {
    Head head;

    // One fixed size; any other buffer is not one.
    if (input.data() == nullptr || input.size() != kSnapshotBytes) {
        return std::nullopt;
    }

    std::memcpy(&head, input.data(), sizeof head);

    // Not this form, a size out of range, or a next handle that is none.
    if (head.tag != kTag || head.version != kVersion || head.used < sizeof head
        || head.used > input.size() || head.next_bank == 0 || head.next_sound == 0) {
        return std::nullopt;
    }

    Snapshot snapshot{
        .next_bank = head.next_bank,
        .next_sound = head.next_sound,
        .group_volumes = head.group_volumes,
        .banks = {},
    };
    std::span<const std::uint8_t> rest = input.subspan(sizeof head, head.used - sizeof head);

    // Every bank there should be, checked as it is read.
    for (std::uint32_t i = 0; i < head.bank_count; ++i) {
        BankHead bank;

        // Cut short in the bank's head.
        if (rest.size() < sizeof bank) {
            return std::nullopt;
        }

        std::memcpy(&bank, rest.data(), sizeof bank);
        rest = rest.subspan(sizeof bank);
        const bool known = std::ranges::find(snapshot.banks, bank.handle, &SnapshotBank::handle)
                           != snapshot.banks.end();

        // No handle, one twice, one that is still to be given out, no file, or one cut short.
        if (bank.handle == 0 || known || bank.handle >= head.next_bank || bank.size == 0
            || bank.size > rest.size()) {
            return std::nullopt;
        }

        snapshot.banks.push_back({bank.handle, rest.first(bank.size)});
        rest = rest.subspan(bank.size);
    }

    // Something is left over: damaged.
    if (!rest.empty()) {
        return std::nullopt;
    }

    return snapshot;
}

}  // namespace openrac::taunter
