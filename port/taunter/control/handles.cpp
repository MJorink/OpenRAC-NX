// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Writes and reads the form handles.h describes.

#include "taunter/control/handles.h"

#include <algorithm>
#include <cstring>

namespace openrac::taunter {
namespace {

// What it begins with. Another form gets another tag: both programs are of one version.
constexpr std::array<char, 8> kTag{'O', 'R', 'A', 'C', 'H', 'N', 'D', '1'};

// What comes before the banks.
struct Head {
    std::array<char, 8> tag{};                                // kTag.
    std::uint32_t bank_count = 0;                             // The banks that follow.
    std::uint32_t next_bank = 0;                              // Handles::next_bank.
    std::uint32_t next_sound = 0;                             // Handles::next_sound.
    std::uint32_t next_stream = 0;                            // Handles::next_stream.
    std::uint64_t playing = 0;                                // Handles::playing.
    std::array<std::int32_t, kVolumeGroups> group_volumes{};  // Handles::group_volumes.
};

static_assert(sizeof(Head) == 96 && sizeof(BankHandle) == 16);

}  // namespace

std::uint64_t checksum(std::span<const std::uint8_t> file) noexcept {
    Checksum sum;

    for (const std::uint8_t byte : file) {
        sum.add(byte);
    }

    return sum.value();
}

std::size_t write_handles(const Handles& handles, std::span<std::uint8_t> output) {
    const std::size_t banks = handles.banks.size() * sizeof(BankHandle);
    const std::size_t size = sizeof(Head) + banks;

    // No room for all of them.
    if (output.size() < size) {
        return 0;
    }

    const Head head{
        .tag = kTag,
        .bank_count = static_cast<std::uint32_t>(handles.banks.size()),
        .next_bank = handles.next_bank,
        .next_sound = handles.next_sound,
        .next_stream = handles.next_stream,
        .playing = handles.playing,
        .group_volumes = handles.group_volumes,
    };

    std::memcpy(output.data(), &head, sizeof head);

    // An empty list has no address.
    if (banks > 0) {
        std::memcpy(&output[sizeof head], handles.banks.data(), banks);
    }

    return size;
}

std::optional<Handles> read_handles(std::span<const std::uint8_t> input) {
    Head head;

    // Too short for a head.
    if (input.data() == nullptr || input.size() < sizeof head) {
        return std::nullopt;
    }

    std::memcpy(&head, input.data(), sizeof head);

    // Another form, cut short, or a next handle that is none.
    if (head.tag != kTag
        || input.size() != sizeof head + std::size_t{head.bank_count} * sizeof(BankHandle)
        || head.next_bank == 0 || head.next_sound == 0 || head.next_stream == 0) {
        return std::nullopt;
    }

    Handles handles{
        .next_bank = head.next_bank,
        .next_sound = head.next_sound,
        .next_stream = head.next_stream,
        .playing = head.playing,
        .group_volumes = head.group_volumes,
        .banks = {},
    };

    // Each bank, checked as it is read.
    for (std::size_t at = sizeof head; at < input.size(); at += sizeof(BankHandle)) {
        BankHandle bank;

        std::memcpy(&bank, &input[at], sizeof bank);

        // No handle, one twice, or one that is still to be given out.
        if (bank.handle == 0 || bank.handle >= head.next_bank
            || std::ranges::find(handles.banks, bank.handle, &BankHandle::handle)
                   != handles.banks.end()) {
            return std::nullopt;
        }

        handles.banks.push_back(bank);
    }

    return handles;
}

}  // namespace openrac::taunter
