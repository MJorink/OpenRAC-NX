// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The colours the game writes to its ties while it runs (tie_colours.h). Going Commando's writer is at
// level 0's 0x36EF68, Up Your Arsenal's is tie_set_colour.

#include "game/common/tie_colours.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "game/common/guest_read.h"

namespace openrac::host {
namespace {

// One descriptor per packet in a tie class (seen in game code: tie_class_prepare_mp).
constexpr std::size_t kTiePacketBytes = 16;

// Converts cache byte offsets in `vertices` to the export's vertex indices in packet order.
void compact_tie_vertices(
    std::span<const std::uint8_t> packets, std::vector<std::uint16_t>& vertices
) {
    // A single walk over the packets covers even an unordered colour list.
    std::sort(vertices.begin(), vertices.end());
    std::size_t cache = 0;
    std::size_t first = 0;
    std::size_t next = 0;
    std::size_t used = 0;

    // Match extractor/gc_tie_colours.py's vertex_colours. It reads byte 10 of each packet and
    // drops the padding up to the next four-word boundary.
    for (std::size_t n = 0; n < packets.size() && next < vertices.size(); n += kTiePacketBytes) {
        const std::size_t length = packets[n + 10];

        // Convert cache offsets to dense vertex indices, skipping padding and partial words.
        while (next < vertices.size() && vertices[next] / sizeof(std::uint32_t) < cache + length) {
            const std::size_t at = vertices[next++];
            const std::size_t word = at / sizeof(std::uint32_t);

            // Dropping padding can only shrink the original 16-bit offset.
            if (at % sizeof(std::uint32_t) == 0 && word >= cache) {
                vertices[used++] = static_cast<std::uint16_t>(first + word - cache);
            }
        }

        first += length;
        cache += (length + 3) & ~std::size_t{3};
    }

    vertices.resize(used);
}

// Returns the vertices tie_set_colour overwrites in the full-detail mesh used by the export.
std::vector<std::uint16_t> tie_colour_vertices(
    std::span<const std::uint8_t> ram, std::uint32_t header
) {
    // The first colour list offset ends at 0x7A. Skip missing or incomplete classes
    // (seen in game code: tie_set_colour).
    if (header == 0 || std::size_t{header} + 0x7A > ram.size()) {
        return {};
    }

    // The first packet table and count, lighting data and first colour list offset
    // (seen in game code: tie_class_prepare_mp and tie_set_colour).
    const std::uint32_t packets = read_guest<std::uint32_t>(ram, header);
    const std::size_t bytes = ram[header + 0xC] * kTiePacketBytes;
    const std::uint32_t data = read_guest<std::uint32_t>(ram, header + 0x34);
    const std::uint16_t offset = read_guest<std::uint16_t>(ram, header + 0x78);
    const std::size_t list = std::size_t{data} + offset;

    // A zero offset means this class has no colour list. Ignore incomplete tables.
    if (offset == 0 || data == 0 || list + sizeof(std::uint16_t) > ram.size() || packets == 0
        || packets + bytes > ram.size()) {
        return {};
    }

    // A count followed by that many cache byte offsets (seen in game code: tie_set_colour).
    const std::size_t size = read_guest<std::uint16_t>(ram, data + offset);

    // A truncated list cannot identify the vertices to colour.
    if (size == 0 || list + (size + 1) * sizeof(std::uint16_t) > ram.size()) {
        return {};
    }

    std::vector<std::uint16_t> vertices(size);
    const std::uint8_t* offsets = ram.data() + list + sizeof(std::uint16_t);

    std::memcpy(vertices.data(), offsets, size * sizeof(std::uint16_t));
    compact_tie_vertices(ram.subspan(packets, bytes), vertices);

    return vertices;
}

}  // namespace

scene::TieColours read_tie_colours(
    std::span<const std::uint8_t> ram, std::span<const std::uint8_t> records, std::uint32_t classes
) {
    // Each tie keeps six bits per channel in the sphere centre when flag 2 is set
    // (seen in game code: tie_set_colour and instance_update_bounds).
    constexpr std::size_t kRecordBytes = 0x20;
    constexpr std::uint32_t kChannel = 0x3F;
    const std::size_t count = records.size() / kRecordBytes;
    scene::TieColours colours;

    // Keep the records in the same order as the captured matrices.
    for (std::size_t n = 0; n < count; ++n) {
        const std::uint8_t* record = records.data() + n * kRecordBytes;

        // Without the flag the sphere bits belong to the coordinates alone.
        if ((record[0x1E] & 2) == 0) {
            continue;
        }

        // Byte 0x1D selects a class pointer (seen in game code: tie_set_colour).
        const std::uint8_t slot = record[0x1D];

        // Allocate lists only for classes the game colours.
        if (colours.vertices.size() <= slot) {
            colours.vertices.resize(std::size_t{slot} + 1);
        }

        // The four-byte class pointers name the same vertices for every post of a class.
        if (colours.vertices[slot].empty()) {
            const std::uint32_t header = read_guest<std::uint32_t>(ram, classes + 4u * slot);

            colours.vertices[slot] = tie_colour_vertices(ram, header);
        }

        // A class without a list keeps its lighting.
        if (colours.vertices[slot].empty()) {
            continue;
        }

        // Restore the high six bits of each RGB byte and full alpha from the first three
        // sphere words (seen in game code: tie_set_colour).
        const std::uint32_t rgba = 0x80000000u | ((record[0] & kChannel) << 2)
                                   | ((record[4] & kChannel) << 10)
                                   | ((record[8] & kChannel) << 18);
        colours.ties.resize(count);
        colours.ties[n] = {rgba, slot};
    }

    return colours;
}

}  // namespace openrac::host
