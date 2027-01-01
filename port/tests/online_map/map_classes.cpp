// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A type's data found in a small level core made here.

#include "assets/online_map/map_classes.h"

#include <cstring>

#include "tests/check.h"
#include "tests/online_map/map_bytes.h"

using namespace openrac::assets;
using namespace openrac::assets::online_map;
using openrac::test::Bytes;

namespace {

// The header's words: the ground's place, the tables and Ratchet's animations.
constexpr std::size_t kHeaderBytes = 0xC0;
constexpr std::size_t kGround = 0x08;
constexpr std::size_t kClasses = 0x18;
constexpr std::size_t kMoves = 0x78;

// How many animations the header lists, and the core's size.
constexpr std::size_t kMoveCount = 256;
constexpr std::size_t kCoreBytes = 0x400;

// Returns a header: the ground at 0x40, types 10 (no data), 20 (at 0x100) and 30 (at 0x200), and
// one of Ratchet's animations at 0x280.
std::vector<u8> header() {
    Bytes out;

    out.text("", kHeaderBytes);
    out.put(kGround, u32{0x40});
    out.put(kClasses, u32{3});
    out.put(kClasses + sizeof(u32), static_cast<u32>(out.size()));
    out.add(u32{0}).add(s32{10}).text("", 24);
    out.add(u32{0x100}).add(s32{20}).text("", 24);
    out.add(u32{0x200}).add(s32{30}).text("", 24);
    out.put(kMoves, static_cast<u32>(out.size()));
    out.add(u32{0x280});

    for (std::size_t n = 1; n < kMoveCount; ++n) {
        out.add(s32{-1});
    }

    return out.get();
}

// A type's data ends where the next piece starts, whatever that is.
void finds_a_types_data() {
    const std::vector<u8> index = header();
    const std::vector<u8> data(kCoreBytes, u8{7});
    const openrac::Result<std::vector<int>> classes = read_classes(index);

    CHECK(classes.has_value() && *classes == (std::vector<int>{10, 20, 30}));
    CHECK(read_class({index, data}, 10).has_value() && read_class({index, data}, 10)->empty());
    CHECK(read_class({index, data}, 20)->size() == 0x100);
    CHECK(read_class({index, data}, 30)->size() == 0x80);
    CHECK(!read_class({index, data}, 40).has_value());
}

// A header with a wrong word in it is refused, not followed.
void survives_a_wrong_header() {
    const std::vector<u8> good = header();
    const std::vector<u8> data(kCoreBytes, u8{7});

    for (std::size_t at = 0; at + sizeof(u32) <= good.size(); at += sizeof(u32)) {
        for (const u32 value : {u32{0xFFFF'FFFF}, u32{0x7FFF'FFFF}, u32{0x0001'0000}}) {
            std::vector<u8> bad = good;

            std::memcpy(bad.data() + at, &value, sizeof value);
            const openrac::Result<std::vector<u8>> made = read_class({bad, data}, 20);

            CHECK(!made.has_value() || made->size() <= kCoreBytes);
        }
    }
}

}  // namespace

int main() {
    finds_a_types_data();
    survives_a_wrong_header();

    return openrac::test::result();
}
