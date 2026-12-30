// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "assets/disc/gc_disc.h"

#include <algorithm>
#include <optional>
#include <set>

#include "assets/disc/wad.h"

namespace openrac::assets::disc {

namespace {

constexpr std::size_t kTocLimit = 0x20'0000;  // past every header on the disc
constexpr std::size_t kLevelEntry = 24;       // three (sector, sector count) pairs
constexpr std::size_t kMaxLevels = 100;
constexpr s32 kLevelHeaderSize = 0x60;

// Where the global headers keep their tables, from the start of the table of contents.
constexpr std::size_t kHeroPacks = 0x4f04;   // the base sector, then four words a pack
constexpr std::size_t kItemBanks = 0x4b3c;   // the base sector, then five words an item
constexpr std::size_t kItemRows = 48;
constexpr std::size_t kFlightBase = 0x3e24;  // the base sector of the three below
constexpr std::size_t kFlightTable = 0x3e58;
constexpr std::size_t kShipBodyTable = 0x48d8;
constexpr std::size_t kShipPaintTable = 0x48f0;

// Whether a header of this size is a level's, audio's or scene's.
bool known_header(s32 size) {
    constexpr s32 sizes[] = {kLevelHeaderSize, 0x1018, 0x1818, 0x2a0, 0x137c, 0x26f0};
    return std::find(std::begin(sizes), std::end(sizes), size) != std::end(sizes);
}

// The header at a disc sector inside the table of contents, or nothing.
std::optional<ByteView> header_at(ByteView toc, s32 sector) {
    if (sector <= static_cast<s32>(kGcTocSector)) {
        return std::nullopt;
    }

    const std::size_t at = (static_cast<std::size_t>(sector) - kGcTocSector) * kSectorSize;

    if (at + 8 > toc.size() || !known_header(toc.s32_at(at))) {
        return std::nullopt;
    }

    const auto size = static_cast<std::size_t>(toc.s32_at(at));

    // A header cut off by the end of the table is none.
    if (size > toc.size() - at) {
        return std::nullopt;
    }

    return toc.sub(at, size, "level part header");
}

// The level table follows the global headers: the first entry whose first two pairs point at
// headers, and whose third does or is empty.
std::size_t level_table(ByteView toc) {
    std::size_t at = 0;

    while (at + kLevelEntry <= toc.size()) {
        const s32 third = toc.s32_at(at + 16);

        if (header_at(toc, toc.s32_at(at)) && header_at(toc, toc.s32_at(at + 8))
            && (third == 0 || header_at(toc, third))) {
            return at;
        }

        const s32 size = toc.s32_at(at);

        // Zeros may pad the last global header.
        if (size == 0) {
            at += 4;
            continue;
        }

        if (size < 8 || size > 0x10000 || size % 4 != 0) {
            break;
        }

        at += static_cast<std::size_t>(size);
    }

    fail("no level table in Going Commando's table of contents");
}

GcRange range_at(ByteView header, std::size_t at) {
    return {header.s32_at(at), header.s32_at(at + 4)};
}

}  // namespace

std::vector<GcLevel> parse_gc_levels(ByteView toc) {
    const std::size_t start = level_table(toc);
    std::size_t first_header = toc.size();
    std::vector<GcLevel> levels;
    std::set<int> ids;

    for (std::size_t slot = 0; slot < kMaxLevels; ++slot) {
        const std::size_t at = start + slot * kLevelEntry;

        // The table ends where the first header it points at begins.
        if (at + kLevelEntry > first_header) {
            break;
        }

        for (std::size_t pair = 0; pair < 3; ++pair) {
            const s32 sector = toc.s32_at(at + pair * 8);

            if (sector == 0) {
                continue;
            }

            const auto header = header_at(toc, sector);

            if (!header) {
                fail("level slot {}: sector {} holds no known header", slot, sector);
            }

            first_header = std::min(
                first_header, (static_cast<std::size_t>(sector) - kGcTocSector) * kSectorSize
            );

            // The audio and scene parts are the game's own to read.
            if (header->size() != static_cast<std::size_t>(kLevelHeaderSize)) {
                continue;
            }

            GcLevel level;
            level.slot = static_cast<int>(slot);
            level.file_sector = header->u32_at(4);
            level.id = header->s32_at(8);
            level.data = range_at(*header, 0x10);
            level.gameplay = range_at(*header, 0x20);

            for (std::size_t i = 0; i < level.chunks.size(); ++i) {
                level.chunks[i] = range_at(*header, 0x30 + i * 8);
            }

            if (!level.data.present() || !level.gameplay.present()) {
                fail("level {} has no level data or gameplay file", level.id);
            }

            if (!ids.insert(level.id).second) {
                fail("two levels in the table have the number {}", level.id);
            }

            levels.push_back(level);
        }
    }

    return levels;
}

GcDisc::GcDisc(IsoImage iso) : m_iso(std::move(iso)) {
    // A damaged image may end inside the table; read what there is.
    const u32 sectors = m_iso.sector_count();

    if (sectors <= kGcTocSector) {
        fail("the image ends before Going Commando's table of contents");
    }

    m_toc = m_iso.read_sectors(
        kGcTocSector, std::min<u32>(kTocLimit / kSectorSize, sectors - kGcTocSector)
    );
    m_levels = parse_gc_levels(m_toc);
}

GcDisc GcDisc::open(const std::filesystem::path& image) {
    return GcDisc(IsoImage::open(image));
}

std::vector<u8> GcDisc::read(const GcLevel& level, const GcRange& range) const {
    if (range.sector < 0 || range.sectors <= 0) {
        fail("level {}: invalid sector range", level.id);
    }

    return m_iso.read_sectors(
        level.file_sector + static_cast<u32>(range.sector), static_cast<u32>(range.sectors)
    );
}

std::vector<u8> GcDisc::global(std::size_t base, std::size_t at) const {
    const ByteView toc(m_toc);
    const GcRange range = range_at(toc, at);

    if (range.sector < 0 || range.sectors <= 0) {
        fail("table of contents +{:#x}: invalid sector range", at);
    }

    return m_iso.read_sectors(
        toc.u32_at(base) + static_cast<u32>(range.sector), static_cast<u32>(range.sectors)
    );
}

GcPack GcDisc::hero_pack(int number) const {
    const std::size_t row = kHeroPacks + 4 + static_cast<std::size_t>(number) * 16;
    return {global(kHeroPacks, row), global(kHeroPacks, row + 8)};
}

std::vector<GcItem> GcDisc::items() const {
    const ByteView toc(m_toc);
    std::vector<GcItem> out;

    for (std::size_t i = 0; i < kItemRows; ++i) {
        const std::size_t row = kItemBanks + 4 + i * 20;
        const s32 o_class = toc.s32_at(row);

        // Rows of class 0 are no item.
        if (o_class == 0) {
            continue;
        }

        const std::vector<u8> bytes = global(kItemBanks, row + 4);
        const ByteView bank(bytes);
        // The bank's offsets count from the table's base sector.
        const s64 start = s64{toc.s32_at(row + 4)} * static_cast<s64>(kSectorSize);
        const auto part = [&](std::size_t at) {
            const s64 offset = s64{bank.u32_at(at)} - start;

            if (offset < 0) {
                fail("item {}: a part starts before its bank", o_class);
            }

            const ByteView raw = bank.tail(static_cast<std::size_t>(offset), "item bank part");
            return is_wad(raw) ? wad_decompress(raw) : raw.to_vector();
        };
        out.push_back({o_class, part(0), part(8)});
    }

    return out;
}

std::vector<u8> GcDisc::ship_body(int number) const {
    return global(kFlightBase, kShipBodyTable + static_cast<std::size_t>(number) * 8);
}

std::vector<u8> GcDisc::ship_paint(int number) const {
    return global(kFlightBase, kShipPaintTable + static_cast<std::size_t>(number) * 8);
}

std::vector<u8> GcDisc::flight(int number) const {
    return global(kFlightBase, kFlightTable + static_cast<std::size_t>(number) * 8);
}

}  // namespace openrac::assets::disc
