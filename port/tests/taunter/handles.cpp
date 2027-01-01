// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The handles that two programs in step agree on (taunter/control/handles.h): what is written comes back, and what is
// damaged is refused. That a program takes another's is in sound_engine_test.cpp.

#include "taunter/control/handles.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include "tests/check.h"

using namespace openrac::taunter;

namespace {

// Where the words of the head are, after the 8-byte tag, and the first bank's handle.
constexpr std::size_t kCountAt = 8;
constexpr std::size_t kNextBankAt = 12;
constexpr std::size_t kNextSoundAt = 16;
constexpr std::size_t kNextStreamAt = 20;
constexpr std::size_t kFirstBankAt = 96;

// Returns the bytes of two banks' handles.
std::vector<std::uint8_t> write_two() {
    Handles handles{
        .next_bank = 9,
        .next_sound = 1000,
        .next_stream = 7,
        .playing = 33,
        .group_volumes = {},
        .banks = {},
    };
    std::vector<std::uint8_t> bytes(4096);

    handles.group_volumes[1] = 0x200;
    handles.banks = {{3, 100, 11}, {8, 50, 22}};
    bytes.resize(write_handles(handles, bytes));

    return bytes;
}

// Returns whether handles with the 32-bit word at `at` set to `value` are still taken.
bool taken_with(std::size_t at, std::uint32_t value) {
    std::vector<std::uint8_t> bytes = write_two();

    std::memcpy(&bytes[at], &value, sizeof value);

    return read_handles(bytes).has_value();
}

// Checks that what is written comes back.
void what_is_written_comes_back() {
    const std::vector<std::uint8_t> bytes = write_two();
    const std::optional<Handles> handles = read_handles(bytes);

    CHECK(bytes.size() == kFirstBankAt + 2 * sizeof(BankHandle));
    CHECK(handles && handles->next_bank == 9 && handles->next_sound == 1000);
    CHECK(handles->next_stream == 7 && handles->playing == 33);
    CHECK(handles->group_volumes[1] == 0x200);
    CHECK(handles->banks.size() == 2 && handles->banks[1].handle == 8);
    CHECK(handles->banks[1].size == 50 && handles->banks[1].sum == 22);

    // Without a bank too.
    std::vector<std::uint8_t> none(kFirstBankAt);

    CHECK(write_handles({}, none) == kFirstBankAt && read_handles(none));
}

// Checks that too little room is said, and each kind of damage found.
void what_is_damaged_is_refused() {
    std::vector<std::uint8_t> bytes = write_two();
    std::vector<std::uint8_t> small(bytes.size() - 1);

    CHECK(write_handles(*read_handles(bytes), small) == 0);
    CHECK(taken_with(kNextBankAt, 10));
    CHECK(!taken_with(0, 0) && !taken_with(kCountAt, 1) && !taken_with(kCountAt, 0xFFFF'FFFF));
    CHECK(!taken_with(kNextBankAt, 0) && !taken_with(kNextSoundAt, 0));
    CHECK(!taken_with(kNextStreamAt, 0));
    // The first bank without a handle, with the second's, and with one that is still to come.
    CHECK(!taken_with(kFirstBankAt, 0) && !taken_with(kFirstBankAt, 8));
    CHECK(!taken_with(kFirstBankAt, 9));
    bytes.pop_back();
    CHECK(!read_handles(bytes) && !read_handles({}));
}

// Checks that one byte makes another checksum.
void a_checksum_tells_files_apart() {
    std::vector<std::uint8_t> file(100, 1);
    const std::uint64_t before = checksum(file);

    CHECK(checksum(file) == before);
    file[99] = 2;
    CHECK(checksum(file) != before);
}

}  // namespace

int main() {
    what_is_written_comes_back();
    what_is_damaged_is_refused();
    a_checksum_tells_files_apart();

    return openrac::test::result();
}
