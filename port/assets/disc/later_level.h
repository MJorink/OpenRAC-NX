// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A level's files on Up Your Arsenal's disc, as extractor/wads.py (WadDisc, level_ranges and
// DATA_SECTIONS) reads them. The table of contents starts at sector 1001: global headers, each
// sized by its first word (the last padded with zeros), then the level table, three (header sector,
// sector count) pairs a level. A level's header is 0x60 bytes: +4 the file's first sector, +8 the
// level's number, +0x10 and +0x20 the (sector, sector count) of the level data and of the gameplay
// file. The level data opens with an (offset, size) pair for each of its parts.

#pragma once

#include <optional>
#include <vector>

#include "assets/bytes.h"
#include "assets/disc/iso9660.h"

namespace openrac::assets::disc {

// Where the files of a level start, in sectors of the disc.
struct LaterLevelPlace {
    u32 data = 0;              // The level data.
    u32 gameplay = 0;          // The gameplay file.
    u32 gameplay_sectors = 0;  // How long the gameplay file is.
    bool deadlocked = false;   // One extra range before the program.
};

// The parts of the level data, by their place in its list.
enum class LaterLevelPart : u8 {
    Program = 0,    // The level's own code and data.
    CoreIndex = 1,  // The core header and its tables.
    CoreData = 9    // What the tables point at.
};

// Reads the table of contents of the disc `iso`. Throws IoError as its reads do.
[[nodiscard]] std::vector<u8> read_later_toc(const IsoImage& iso);

// Returns where level `level` is, or nothing when the table of contents `toc` does not list it.
// On Deadlocked only the level program is used.
[[nodiscard]] std::optional<LaterLevelPlace> find_later_level(
    ByteView toc, int level, bool deadlocked = false
);

// Deadlocked's menu program is in a global header, outside the level table.
[[nodiscard]] std::vector<u8> read_frontend_program(const IsoImage& iso, ByteView toc);

// Reads part `part` of the level at `place`, unpacked; empty when the level has none. Throws
// AssetError or IoError.
[[nodiscard]] std::vector<u8> read_later_part(
    const IsoImage& iso, const LaterLevelPlace& place, LaterLevelPart part
);

// Reads the gameplay file of the level at `place`, unpacked. Throws AssetError or IoError.
[[nodiscard]] std::vector<u8> read_later_gameplay(
    const IsoImage& iso, const LaterLevelPlace& place
);

}  // namespace openrac::assets::disc
