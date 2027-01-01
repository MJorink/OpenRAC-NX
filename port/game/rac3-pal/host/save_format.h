/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's save file, read without the game (play.c's save_info and save_check, and a
 * unit test: port/tests/rac3_save_test.c). launcher/docs/RAC3_SAVE_FORMAT.md has the layout. It is
 * Going Commando's container (rac2/host/save_format.h) with other tables: SavePack (func_0039E9C0)
 * writes it, the card code (func_0039C7F0) reads it back, section by section (func_0039ED78):
 *
 *   +0  u32 the global section's size, +4 u32 a level section's size (func_0039EA88 of the global
 *       table 0x00332388 and of the level table 0x00332618), then the global section and 37 level
 *       sections (func_0039E9C0 loops 0x25 times).
 *   a section: u32 its data's size (the section less these 8 bytes), u32 the data's CRC-16
 *       (func_0039EAC0: rac1's and rac2's, 0 for data longer than the global section), then
 *       chunks {s32 id, u32 size, the bytes, padded to 4}, ended by {-1, 0} (func_0039EBA8).
 *
 * The global chunks read here: 0 the level the save resumes on (D_001D545C; -1 in an empty slot:
 * the game writes all four slots so when it makes its folder), 39 the progress block (0x00142660,
 * its first word the bolts), 3 the play time (D_001D5528) in ticks, 60 a second on every disc: the
 * Load page's slot list (func_003B7748) shows hours as ticks / 216000 and minutes as ticks / 3600
 * less 60 an hour. Checked against the files the game writes on a fresh card (a hidden run of the
 * port): 134,992 bytes, both sizes and every checksum as here. */
#ifndef OPENRAC_RAC3_SAVE_FORMAT_H
#define OPENRAC_RAC3_SAVE_FORMAT_H

#include <stdint.h>
#include <string.h>

#include "../../common/lib/save_sections.h"

/* The sizes of the global section, a level section and the whole file, and the level sections'
 * count (measured). */
#define RAC3_SAVE_GLOBAL_SIZE 14216u
#define RAC3_SAVE_LEVEL_SIZE 3264u
#define RAC3_SAVE_LEVELS 37u
#define RAC3_SAVE_SIZE (8u + RAC3_SAVE_GLOBAL_SIZE + RAC3_SAVE_LEVELS * RAC3_SAVE_LEVEL_SIZE)
/* The play time's ticks a second, 60 on every disc (seen in game code: func_003B7748). */
#define RAC3_SAVE_TICKS_A_SECOND 60
/* A save's level must be one the game numbers (1..55; 0 is none). */
#define RAC3_SAVE_LEVEL_LIMIT 56
/* The slots, save0.bin to save3.bin (the card code's listing takes "save" and one digit under 4). */
#define RAC3_SAVE_SLOTS 4

/* The global chunks read here: the level, the play time and the progress block (seen in game code:
 * func_0039E9C0). */
#define RAC3_SAVE_CHUNK_LEVEL 0
#define RAC3_SAVE_CHUNK_TIME 3
#define RAC3_SAVE_CHUNK_PROGRESS 39

/* The sizes, for the container the two games share (common/lib/save_sections.h). */
static const openrac_save_sizes rac3_save_sizes =
    {RAC3_SAVE_GLOBAL_SIZE, RAC3_SAVE_LEVEL_SIZE, RAC3_SAVE_LEVELS};

/* Reads the 32-bit word at `at`, which may be unaligned. */
static inline uint32_t rac3_save_u32(const uint8_t* at) {
    return openrac_save_u32(at);
}

/* The checksum of `size` bytes (func_0039EAC0). */
static inline uint32_t rac3_save_crc16(const uint8_t* data, uint32_t size) {
    return openrac_save_crc16(data, size, RAC3_SAVE_GLOBAL_SIZE);
}

/* Chunk `id` of the section: its bytes and size, NULL for none. */
static inline const uint8_t* rac3_save_chunk(
    const uint8_t* section, uint32_t size, int32_t id, uint32_t* bytes_out
) {
    return openrac_save_chunk(section, size, id, bytes_out);
}

/* Returns 1 when the file's size, its two section sizes and its global section are the game's. */
static inline int rac3_save_head_ok(const uint8_t* save, uint32_t size) {
    return openrac_save_head_ok(save, size, &rac3_save_sizes);
}

/* Whether `save` is a whole save the game would load. */
static inline int rac3_save_whole(const uint8_t* save, uint32_t size) {
    return openrac_save_whole(save, size, &rac3_save_sizes);
}

/* What a save holds: 1 and the fields for a save of a level (an empty slot's level is -1), 0
 * otherwise. Reads the sizes and the global section (its checksum too). */
static inline int rac3_save_info(
    const uint8_t* save, uint32_t size, int32_t* level, int32_t* bolts, int32_t* seconds
) {
    /* A save whose head fails holds nothing to read. */
    if (!rac3_save_head_ok(save, size)) {
        return 0;
    }

    const uint8_t* global = save + 8;
    uint32_t bytes = 0;

    const uint8_t* at =
        rac3_save_chunk(global, RAC3_SAVE_GLOBAL_SIZE, RAC3_SAVE_CHUNK_LEVEL, &bytes);

    /* The level chunk is one word. */
    if (at == NULL || bytes != 4) {
        return 0;
    }

    *level = (int32_t)rac3_save_u32(at);
    at = rac3_save_chunk(global, RAC3_SAVE_GLOBAL_SIZE, RAC3_SAVE_CHUNK_PROGRESS, &bytes);

    /* The progress block's first word is the bolts. */
    if (at == NULL || bytes < 4) {
        return 0;
    }

    *bolts = (int32_t)rac3_save_u32(at);
    at = rac3_save_chunk(global, RAC3_SAVE_GLOBAL_SIZE, RAC3_SAVE_CHUNK_TIME, &bytes);

    /* The play time chunk is one word of ticks. */
    if (at == NULL || bytes != 4) {
        return 0;
    }

    *seconds = (int32_t)(rac3_save_u32(at) / RAC3_SAVE_TICKS_A_SECOND);

    return *level > 0 && *level < RAC3_SAVE_LEVEL_LIMIT;
}

#endif /* OPENRAC_RAC3_SAVE_FORMAT_H */
