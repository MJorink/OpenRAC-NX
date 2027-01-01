// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// An Up Your Arsenal level found and read on a small disc image made here.

#include "assets/disc/later_level.h"

#include "assets/disc/wad.h"
#include "tests/check.h"
#include "tests/disc/synthetic_disc.h"

using namespace openrac::assets;
using namespace openrac::assets::disc;
using namespace openrac::test;

namespace {

// Where things are on the image, in sectors: the table of contents, the level's three headers
// after it, and its file.
constexpr std::size_t kToc = 1001;
constexpr std::size_t kSoundHeader = 1003;
constexpr std::size_t kLevelHeader = 1004;
constexpr std::size_t kFile = 1010;
constexpr std::size_t kSectors = 1020;

// Where in the file the level data and the gameplay file are, in sectors.
constexpr std::size_t kData = 1;
constexpr std::size_t kGameplay = 3;

constexpr int kLevel = 44;

// Returns some bytes that a WAD stream can hold.
std::vector<u8> words(u8 first) {
    return {first, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
}

// Returns an image with one level: its program is packed, its core index is not, and it has no core
// data. Its gameplay file is packed.
std::vector<u8> image() {
    std::vector<u8> out = make_iso(kSectors, {});
    const std::size_t toc = kToc * kSs;

    const auto copy = [&out](std::size_t at, const std::vector<u8>& bytes) {
        std::copy(bytes.begin(), bytes.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
    };

    // A global header, zeros after it, then the level table: sound, level, no scenes.
    put32(out, toc, 0x10);
    put32(out, toc + 0x18, kSoundHeader);
    put32(out, toc + 0x1C, 1);
    put32(out, toc + 0x20, kLevelHeader);
    put32(out, toc + 0x24, 1);
    put32(out, kSoundHeader * kSs, 0x1018);

    const std::size_t header = kLevelHeader * kSs;
    const std::vector<u8> program = wad_compress(words(1));
    const std::vector<u8> gameplay = wad_compress(words(77));

    put32(out, header, 0x60);
    put32(out, header + 0x04, kFile);
    put32(out, header + 0x08, kLevel);
    put32(out, header + 0x10, kData);
    put32(out, header + 0x14, 2);
    put32(out, header + 0x20, kGameplay);
    put32(out, header + 0x24, 1);

    const std::size_t data = (kFile + kData) * kSs;

    put32(out, data, 0x80);
    put32(out, data + 0x04, program.size());
    put32(out, data + 0x08, 0x400);
    put32(out, data + 0x0C, 16);
    copy(data + 0x80, program);
    copy(data + 0x400, words(9));
    copy((kFile + kGameplay) * kSs, gameplay);

    return out;
}

// The level's parts come unpacked, and a level that is not there is none.
void reads_a_level() {
    const IsoImage iso = IsoImage(image_in_memory(image()));
    const std::vector<u8> toc = read_later_toc(iso);
    const std::optional<LaterLevelPlace> place = find_later_level(toc, kLevel);

    CHECK(!find_later_level(toc, kLevel + 1).has_value());
    CHECK(place.has_value());

    // The checks below read the level.
    if (!place.has_value()) {
        return;
    }

    CHECK(read_later_part(iso, *place, LaterLevelPart::Program) == words(1));
    CHECK(read_later_part(iso, *place, LaterLevelPart::CoreIndex) == words(9));
    CHECK(read_later_part(iso, *place, LaterLevelPart::CoreData).empty());

    // The gameplay file is as long as the header says, or as its stream.
    CHECK(read_later_gameplay(iso, *place) == words(77));
}

// Deadlocked's larger header moves the data sector, and the program is the second range.
void reads_deadlocked() {
    auto bytes = image();
    const std::size_t header = kLevelHeader * kSs;

    put32(bytes, header, 0xC68);
    put32(bytes, header + 0x10, 0);
    put32(bytes, header + 0x18, kData);
    const IsoImage iso(image_in_memory(bytes));
    const auto toc = read_later_toc(iso);
    const auto place = find_later_level(toc, kLevel, true);

    CHECK(!find_later_level(toc, kLevel));
    CHECK(place.has_value());

    if (place) {
        CHECK(read_later_part(iso, *place, LaterLevelPart::Program) == words(9));
    }

    CHECK(read_frontend_program(iso, toc).empty());
    std::vector<u8> global(0x50);

    put32(global, 0, 0x50);
    put32(global, 4, kFile);
    put32(global, 0x20, kData);
    put32(global, 0x24, 1);
    CHECK(read_frontend_program(iso, global) == iso.read_sectors(kFile + kData, 1));
}

// An image that ends early, or a table that is none, has no level.
void refuses_other_discs() {
    const std::vector<u8> cut = make_iso(kToc, {});

    CHECK(!find_later_level(read_later_toc(IsoImage(image_in_memory(cut))), kLevel).has_value());

    std::vector<u8> wrong = image();

    put32(wrong, kToc * kSs, 7);
    CHECK(!find_later_level(read_later_toc(IsoImage(image_in_memory(wrong))), kLevel).has_value());
}

}  // namespace

int main() {
    reads_a_level();
    reads_deadlocked();
    refuses_other_discs();

    return openrac::test::result();
}
