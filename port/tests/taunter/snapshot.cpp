// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The sound's part of a save state (taunter/control/snapshot.h): what is written comes back, and each
// way a file can be damaged is refused. registry.cpp holds the form itself.

#include "taunter/control/snapshot.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include "tests/check.h"

using namespace openrac::taunter;

namespace {

// Where the words of the head are: after the 8-byte tag, then those of the first bank after the 16
// volumes.
constexpr std::size_t kVersionAt = 8;
constexpr std::size_t kUsedAt = 12;
constexpr std::size_t kCountAt = 16;
constexpr std::size_t kNextBankAt = 20;
constexpr std::size_t kNextSoundAt = 24;
constexpr std::size_t kFirstBankAt = 92;

// A snapshot of two small files that are no banks: the form does not look into them.
const std::vector<std::uint8_t> kFirstFile(100, 1);
const std::vector<std::uint8_t> kSecondFile(50, 2);

// Returns the bytes of that snapshot.
std::vector<std::uint8_t> write_two() {
    std::vector<std::uint8_t> bytes(kSnapshotBytes, 0xFF);
    Snapshot snapshot{.next_bank = 9, .next_sound = 1000, .group_volumes = {}, .banks = {}};

    snapshot.group_volumes.fill(0x400);
    snapshot.group_volumes[1] = 0x200;
    snapshot.banks = {{3, kFirstFile}, {8, kSecondFile}};
    CHECK(write_snapshot(snapshot, bytes));

    return bytes;
}

// Returns whether a snapshot with the 32-bit word at `at` set to `value` is still taken.
bool taken_with(std::size_t at, std::uint32_t value) {
    std::vector<std::uint8_t> bytes = write_two();

    std::memcpy(&bytes[at], &value, sizeof value);

    return read_snapshot(bytes).has_value();
}

// Checks that what is written comes back, and that nothing of the buffer's past stays in it.
void what_is_written_comes_back() {
    const std::vector<std::uint8_t> bytes = write_two();
    const std::optional<Snapshot> snapshot = read_snapshot(bytes);

    CHECK(snapshot.has_value());
    CHECK(snapshot->next_bank == 9 && snapshot->next_sound == 1000);
    CHECK(snapshot->group_volumes[0] == 0x400 && snapshot->group_volumes[1] == 0x200);
    CHECK(snapshot->banks.size() == 2);
    CHECK(snapshot->banks[0].handle == 3 && snapshot->banks[1].handle == 8);
    CHECK(std::ranges::equal(snapshot->banks[0].file, kFirstFile));
    CHECK(std::ranges::equal(snapshot->banks[1].file, kSecondFile));
    CHECK(bytes.back() == 0);
}

// Checks that a buffer of another size, and banks that do not fit, are not written.
void what_does_not_fit_is_refused() {
    std::vector<std::uint8_t> bytes(kSnapshotBytes);
    std::vector<std::uint8_t> small(kSnapshotBytes - 1);
    // One byte more than the room after the two heads.
    const std::vector<std::uint8_t> large(kSnapshotBytes - kFirstBankAt - 8 + 1);
    Snapshot snapshot;

    CHECK(!write_snapshot(snapshot, small));
    CHECK(!write_snapshot(snapshot, {}));
    snapshot.banks = {{1, large}};
    CHECK(!write_snapshot(snapshot, bytes));
    snapshot.banks = {{1, std::span(large).first(large.size() - 1)}};
    CHECK(write_snapshot(snapshot, bytes));
    // No room is left for a second one's head.
    snapshot.banks.push_back({2, kFirstFile});
    CHECK(!write_snapshot(snapshot, bytes));
}

// Checks each way the file can be damaged.
void a_damaged_one_is_refused() {
    CHECK(!read_snapshot({}));
    CHECK(!read_snapshot(std::vector<std::uint8_t>(100)));
    CHECK(taken_with(kVersionAt, 1));
    CHECK(!taken_with(0, 0));  // the tag
    CHECK(!taken_with(kVersionAt, 2));
    CHECK(!taken_with(kNextBankAt, 0));
    CHECK(!taken_with(kNextBankAt, 8));  // the second bank has that handle
    CHECK(!taken_with(kNextSoundAt, 0));

    // The size in use: 92 + (8 + 100) + (8 + 50) bytes, and others.
    constexpr std::uint32_t kUsed = 258;

    CHECK(taken_with(kUsedAt, kUsed));
    CHECK(!taken_with(kUsedAt, kUsed - 1));
    CHECK(!taken_with(kUsedAt, kUsed + 1));
    CHECK(!taken_with(kUsedAt, kFirstBankAt - 1));
    CHECK(!taken_with(kUsedAt, 0xFFFF'FFFF));
    CHECK(!taken_with(kCountAt, 1));
    CHECK(!taken_with(kCountAt, 3));
    CHECK(!taken_with(kCountAt, 0xFFFF'FFFF));

    // The first bank's handle and size.
    CHECK(!taken_with(kFirstBankAt, 0));
    CHECK(!taken_with(kFirstBankAt, 8));
    CHECK(!taken_with(kFirstBankAt + 4, 0));
    CHECK(!taken_with(kFirstBankAt + 4, 0xFFFF'FFFF));
}

}  // namespace

int main() {
    what_is_written_comes_back();
    what_does_not_fit_is_refused();
    a_damaged_one_is_refused();

    return openrac::test::result();
}
