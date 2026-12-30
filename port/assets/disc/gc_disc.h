// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Going Commando's disc: its table of contents (sector 1001, also the file RC2.HDR) and the files
// it names. The C++ form of extractor/wads.py, which says where each fact comes from: a run of
// global headers, each starting with its own size and the sector of its file, then the level table,
// three (sector, sector count) pairs per level, each pointing at a level, audio or scene header in
// the table of contents itself. Ratchet & Clank's (disc/toc.h) is laid out differently.

#pragma once

#include <array>
#include <filesystem>
#include <vector>

#include "assets/bytes.h"
#include "assets/disc/iso9660.h"

namespace openrac::assets::disc {

inline constexpr u32 kGcTocSector = 1001;
// The executable's (cos, sin) table the terrain is lit by, on the v1.01 disc.
inline constexpr u32 kGcNormalTableAddress = 0x0023'8f00;

// A range of sectors, relative to the file it is in.
struct GcRange {
    s32 sector = 0;
    s32 sectors = 0;

    bool present() const { return sectors > 0; }
};

struct GcLevel {
    int id = 0;           // the number the game loads it by (its header's +8)
    int slot = 0;         // its place in the level table
    u32 file_sector = 0;  // the level file's first sector
    GcRange data;
    GcRange gameplay;
    // The streamed chunks (terrain and collision); the first is the core's own.
    std::array<GcRange, 3> chunks{};
};

// The levels a table of contents names, in the table's order. Throws when there is no level table.
std::vector<GcLevel> parse_gc_levels(ByteView toc);

// A pack of Ratchet's: the file his class's (or the wrench's) packets are in, and its textures.
struct GcPack {
    std::vector<u8> mesh;
    std::vector<u8> textures;
};

// An item the game loads when Ratchet takes it out, both parts decompressed.
struct GcItem {
    int o_class = 0;
    std::vector<u8> blob;
    std::vector<u8> textures;
};

class GcDisc {
public:
    static constexpr int kLooks = 9;        // his packs: his armours...
    static constexpr int kWrenches = 3;     // ...then the forms of his wrench
    static constexpr int kShipBodies = 3;   // his ship's hulls
    static constexpr int kShipPaints = 18;  // and its paint jobs
    static constexpr int kFlights = 4;

    explicit GcDisc(IsoImage iso);
    static GcDisc open(const std::filesystem::path& image);

    const IsoImage& iso() const { return m_iso; }
    const std::vector<GcLevel>& levels() const { return m_levels; }

    // A range of a level's file, as stored.
    std::vector<u8> read(const GcLevel& level, const GcRange& range) const;

    GcPack hero_pack(int number) const;  // kLooks looks, then kWrenches wrenches
    std::vector<GcItem> items() const;
    std::vector<u8> ship_body(int number) const;
    std::vector<u8> ship_paint(int number) const;  // one texture record
    std::vector<u8> flight(int number) const;      // the lump, as stored

private:
    // The sectors of a (sector, count) pair at `at`, relative to the sector the word at `base` holds.
    std::vector<u8> global(std::size_t base, std::size_t at) const;

    IsoImage m_iso;
    std::vector<u8> m_toc;
    std::vector<GcLevel> m_levels;
};

}  // namespace openrac::assets::disc
