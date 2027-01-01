// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Finds and reads a level's files on Up Your Arsenal's disc (later_level.h).

#include "assets/disc/later_level.h"

#include <algorithm>
#include <array>
#include <utility>

#include "assets/disc/wad.h"

namespace openrac::assets::disc {
namespace {

// The table of contents: its first sector and how much of it is read (wads.TOC_LIMIT).
constexpr u32 kTocSector = 1001;
constexpr u64 kTocLimit = 0x200000;

// An entry of the level table, three pairs of words, and the most entries (wads.MAX_LEVELS).
constexpr std::size_t kPair = 8;
constexpr std::size_t kEntry = 3 * kPair;
constexpr std::size_t kMostLevels = 100;

// A level header's size and its fields.
constexpr u32 kLevelHeader = 0x60;
constexpr std::size_t kFile = 0x04;
constexpr std::size_t kNumber = 0x08;
constexpr std::size_t kData = 0x10;
constexpr std::size_t kGameplay = 0x20;

// Returns the word at `at` of `toc`, 0 past its end.
s32 word(ByteView toc, std::size_t at) {
    return at + sizeof(s32) <= toc.size() ? toc.read<s32>(at) : 0;
}

// Returns where the header at sector `sector` starts in the table of contents.
std::size_t header_at(s32 sector) {
    return (static_cast<std::size_t>(sector) - kTocSector) * kSectorSize;
}

// Returns the size of the header at sector `sector`, 0 when there is none.
u32 header_size(ByteView toc, s32 sector) {
    // The sizes a header can have (wads.HEADER_KINDS).
    constexpr std::array<u32, 7> kSizes{0x60, 0xC68, 0x1018, 0x1818, 0x2A0, 0x137C, 0x26F0};

    // A header lies after the table's first sector.
    if (sector <= static_cast<s32>(kTocSector)) {
        return 0;
    }

    const auto size = static_cast<u32>(word(toc, header_at(sector)));

    return std::find(kSizes.begin(), kSizes.end(), size) != kSizes.end() ? size : 0;
}

// Returns where the level table starts: the first entry whose first two pairs point at headers and
// whose third does too or is empty.
// For Deadlocked's front end stop instead at the global header with the menu program.
std::optional<std::size_t> level_table(ByteView toc, bool frontend = false) {
    // The largest global header; a larger first word is none.
    constexpr s32 kLargestHeader = 0x10000;

    std::size_t at = 0;

    // Over the global headers, until the table or the end.
    while (at + kEntry <= toc.size()) {
        const s32 third = word(toc, at + 2 * kPair);

        // This is the table.
        if (header_size(toc, word(toc, at)) != 0 && header_size(toc, word(toc, at + kPair)) != 0
            && (third == 0 || header_size(toc, third) != 0)) {
            return frontend ? std::nullopt : std::optional{at};
        }

        const s32 size = word(toc, at);

        // Not zeros behind the last header, and no header either.
        if (size != 0 && (size < 8 || size > kLargestHeader || size % 4 != 0)) {
            return std::nullopt;
        }

        if (frontend && size == 0x50 && at + 0x50 <= toc.size()) {
            return at;
        }

        // Zeros go a word at a time.
        at += size == 0 ? sizeof(s32) : static_cast<std::size_t>(size);
    }

    return std::nullopt;
}

// Returns `bytes` unpacked when they are a WAD stream, else as they are.
std::vector<u8> unpacked(std::vector<u8> bytes) {
    return is_wad(bytes) ? wad_decompress(bytes) : std::move(bytes);
}

}  // namespace

std::vector<u8> read_later_toc(const IsoImage& iso) {
    const u64 sectors = iso.sector_count();
    const u64 size = sectors > kTocSector ? (sectors - kTocSector) * kSectorSize : 0;

    return iso.read_bytes(u64{kTocSector} * kSectorSize, std::min(kTocLimit, size));
}

std::vector<u8> read_frontend_program(const IsoImage& iso, ByteView toc) {
    const auto header = level_table(toc, true);

    if (!header) {
        return {};
    }

    // The file's first sector and the (sector, count) of its menu program.
    const s32 file = word(toc, *header + kFile);
    const s32 start = word(toc, *header + 0x20);
    const s32 count = word(toc, *header + 0x24);

    if (file < 0 || start < 0 || count <= 0) {
        return {};
    }

    return iso
        .read_sectors(static_cast<u32>(file) + static_cast<u32>(start), static_cast<u32>(count));
}

std::optional<LaterLevelPlace> find_later_level(ByteView toc, int level, bool deadlocked) {
    const std::optional<std::size_t> table = level_table(toc);

    // Not a later game's disc.
    if (!table) {
        return std::nullopt;
    }

    const std::size_t end = std::min(toc.size(), *table + kMostLevels * kEntry);

    // Any of an entry's three pairs may be the level's.
    for (std::size_t at = *table; at + kPair <= end; at += kPair) {
        const s32 sector = word(toc, at);

        // The level's sound or scenes, or nothing.
        if (header_size(toc, sector) != (deadlocked ? 0xC68u : kLevelHeader)) {
            continue;
        }

        const std::size_t header = header_at(sector);

        // Another level's.
        if (word(toc, header + kNumber) != level) {
            continue;
        }

        const auto file = static_cast<u32>(word(toc, header + kFile));

        if (deadlocked) {
            return LaterLevelPlace{
                .data = file + static_cast<u32>(word(toc, header + 0x18)), .deadlocked = true
            };
        }

        return LaterLevelPlace{
            file + static_cast<u32>(word(toc, header + kData)),
            file + static_cast<u32>(word(toc, header + kGameplay)),
            static_cast<u32>(word(toc, header + kGameplay + sizeof(s32)))
        };
    }

    return std::nullopt;
}

std::vector<u8> read_later_part(
    const IsoImage& iso, const LaterLevelPlace& place, LaterLevelPart part
) {
    const u64 data = u64{place.data} * kSectorSize;
    const u64 index = static_cast<u64>(part) + (place.deadlocked ? 1u : 0u);
    const std::vector<u8> slot = iso.read_bytes(data + index * kPair, kPair);
    const s32 offset = word(slot, 0);
    const s32 size = word(slot, sizeof(s32));

    // The level has no such part.
    if (size <= 0) {
        return {};
    }

    return unpacked(iso.read_bytes(data + static_cast<u64>(offset), static_cast<u64>(size)));
}

std::vector<u8> read_later_gameplay(const IsoImage& iso, const LaterLevelPlace& place) {
    return unpacked(iso.read_sectors(place.gameplay, place.gameplay_sectors));
}

}  // namespace openrac::assets::disc
