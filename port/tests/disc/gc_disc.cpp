// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Going Commando's level table, on a synthetic table of contents.

#include "assets/disc/gc_disc.h"

#include "tests/check.h"

using namespace openrac::assets;
using namespace openrac::assets::disc;

namespace {

// A global header of 0x20 bytes, 8 bytes of padding, then two levels of three pairs each; their
// headers are in the sectors after the first.
ByteWriter toc() {
    ByteWriter w;
    w.put_bytes(std::vector<u8>(7 * kSectorSize));
    w.put_at<s32>(0, 0x20);
    const std::size_t table = 0x28;
    const auto pair = [&](std::size_t slot, std::size_t n, std::size_t sector) {
        w.put_at<s32>(table + slot * 24 + n * 8, static_cast<s32>(kGcTocSector + sector));
        w.put_at<s32>(table + slot * 24 + n * 8 + 4, 1);
    };
    pair(0, 0, 1);
    pair(0, 1, 2);  // no scene part
    pair(1, 0, 3);
    pair(1, 1, 2);
    pair(1, 2, 4);
    const auto level = [&](std::size_t sector, s32 id, s32 file) {
        const std::size_t at = sector * kSectorSize;
        w.put_at<s32>(at, 0x60);
        w.put_at<s32>(at + 4, file);
        w.put_at<s32>(at + 8, id);
        w.put_at<s32>(at + 0x10, 7);
        w.put_at<s32>(at + 0x14, 70);
        w.put_at<s32>(at + 0x20, 90);
        w.put_at<s32>(at + 0x24, 9);
    };
    level(1, 0, 5000);
    level(3, 22, 6000);
    w.put_at<s32>(3 * kSectorSize + 0x38, 400);  // a second chunk
    w.put_at<s32>(3 * kSectorSize + 0x3c, 4);
    w.put_at<s32>(2 * kSectorSize, 0x1018);
    w.put_at<s32>(4 * kSectorSize, 0x137c);
    return w;
}

bool refused(const ByteWriter& w) {
    try {
        parse_gc_levels(w.bytes());
    } catch (const AssetError&) {
        return true;
    }
    return false;
}

}  // namespace

int main() {
    const auto levels = parse_gc_levels(toc().bytes());
    CHECK(levels.size() == 2);
    CHECK(levels[0].id == 0 && levels[0].slot == 0 && levels[0].file_sector == 5000);
    CHECK(levels[0].data.sector == 7 && levels[0].data.sectors == 70);
    CHECK(levels[0].gameplay.sector == 90 && !levels[0].chunks[1].present());
    CHECK(levels[1].id == 22 && levels[1].slot == 1);
    CHECK(levels[1].chunks[1].present() && levels[1].chunks[1].sector == 400);

    ByteWriter twice = toc();
    twice.put_at<s32>(3 * kSectorSize + 8, 0);
    CHECK(refused(twice));
    ByteWriter empty = toc();
    empty.put_at<s32>(kSectorSize + 0x14, 0);
    CHECK(refused(empty));
    CHECK(refused(ByteWriter{}));
    return openrac::test::result();
}
