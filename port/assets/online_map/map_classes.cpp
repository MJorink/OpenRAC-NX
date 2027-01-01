// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads a level core's table of object types, and finds where a type's data ends (map_classes.h).

#include "assets/online_map/map_classes.h"

#include <algorithm>
#include <array>

namespace openrac::assets::online_map {
namespace {

// The header's word pair (count, offset) of the table of object types, and an entry's size: where
// its data starts, then its number.
constexpr std::size_t kClasses = 0x18;
constexpr std::size_t kClassBytes = 32;

// One table of the header: its word pair, and its entries' size. Each entry starts with the offset
// of its data.
struct Table {
    std::size_t at = 0;
    std::size_t entry = 0;
};

// Returns the first word of each entry of `table`.
std::vector<u32> starts_of(ByteView index, Table table) {
    const u32 count = index.read<u32>(table.at, "level core");
    const u32 offset = index.read<u32>(table.at + sizeof(u32), "level core");
    std::vector<u32> out;

    for (std::size_t n = 0; n < count; ++n) {
        out.push_back(index.read<u32>(offset + n * table.entry, "level core"));
    }

    return out;
}

// Returns where the piece of the core that starts at `start` ends: the next piece's start.
std::size_t end_of(const LevelCore& core, std::size_t start) {
    // The header's words that name one piece each: the ground, its lights, the sky, the solid
    // ground, the textures and the objects' sounds.
    constexpr std::array<std::size_t, 6> kPieces{0x08, 0x0C, 0x10, 0x14, 0x60, 0xB4};
    // The tables whose entries name one: the types of objects, buildings and plants.
    constexpr std::array<Table, 3> kTables{{{kClasses, kClassBytes}, {0x20, 32}, {0x28, 48}}};
    // Ratchet's own animations: a list of this many in the header.
    constexpr std::size_t kMoves = 0x78;
    constexpr std::size_t kMoveCount = 256;

    std::size_t out = core.data.size();

    const auto take = [&out, start](u32 other) {
        out = other > start ? std::min<std::size_t>(out, other) : out;
    };

    for (const std::size_t word : kPieces) {
        take(core.index.read<u32>(word, "level core"));
    }

    for (const Table& table : kTables) {
        std::ranges::for_each(starts_of(core.index, table), take);
    }

    const u32 moves = core.index.read<u32>(kMoves, "level core");

    // A level without him has no list.
    for (std::size_t n = 0; moves != 0 && n < kMoveCount; ++n) {
        const s32 move = core.index.read<s32>(moves + n * sizeof(s32), "level core");

        take(move > 0 ? static_cast<u32>(move) : 0);
    }

    return out;
}

}  // namespace

Result<std::vector<int>> read_classes(ByteView index) {
    // A table past the end throws.
    try {
        const u32 count = index.read<u32>(kClasses, "level core");
        const u32 offset = index.read<u32>(kClasses + sizeof(u32), "level core");
        std::vector<int> out;

        for (std::size_t n = 0; n < count; ++n) {
            out.push_back(index.read<s32>(offset + n * kClassBytes + sizeof(u32), "level core"));
        }

        return out;
    } catch (const std::exception& error) {
        return unexpected({error.what()});
    }
}

Result<std::vector<u8>> read_class(const LevelCore& core, int class_id) {
    const Result<std::vector<int>> classes = read_classes(core.index);

    if (!classes.has_value()) {
        return unexpected(classes.error());
    }

    const auto found = std::ranges::find(*classes, class_id);

    if (found == classes->end()) {
        return unexpected({"its own map lacks a borrowed type"});
    }

    // A table past the end throws, as data past it does.
    try {
        const std::size_t start = starts_of(
            core.index, {kClasses, kClassBytes}
        )[static_cast<std::size_t>(found - classes->begin())];

        // A type with nothing to draw.
        if (start == 0) {
            return std::vector<u8>{};
        }

        const std::size_t end = end_of(core, start);

        core.data.check(start, 1, "a type's data");

        return core.data.sub(start, end - start, "a type's data").to_vector();
    } catch (const std::exception& error) {
        return unexpected({error.what()});
    }
}

}  // namespace openrac::assets::online_map
