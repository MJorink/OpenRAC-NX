/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The save file container Up Your Arsenal and Deadlocked share, read without the game: each game's
 * save_format.h gives the sizes and the chunks (rac3-pal/host, rac4-ntsc/host).
 *
 *   +0  u32 the global section's size, +4 u32 a level section's size, then the global section and
 *       the level sections.
 *   a section: u32 its data's size (the section less these 8 bytes), u32 the data's CRC-16 (0 for
 *       data longer than the global section), then chunks {s32 id, u32 size, the bytes, padded to
 *       4}, ended by {-1, 0}. */
#ifndef OPENRAC_SAVE_SECTIONS_H
#define OPENRAC_SAVE_SECTIONS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A game's sizes: the global section, a level section and how many of those there are. */
typedef struct openrac_save_sizes {
    uint32_t global_size;
    uint32_t level_size;
    uint32_t levels;
} openrac_save_sizes;

/* Reads the 32-bit word at `at`, which may be unaligned. */
static inline uint32_t openrac_save_u32(const uint8_t* at) {
    uint32_t v;

    memcpy(&v, at, sizeof v);
    return v;
}

/* The register seeded with 0xEDB88320, polynomial 0x1F45, the high bit first, the low 16 bits kept;
 * 0 (a checksum that always fails) for data longer than `limit`, the global section. */
static inline uint32_t openrac_save_crc16(const uint8_t* data, uint32_t size, uint32_t limit) {
    /* The games give 0 for data longer than the global section. */
    if (size > limit) {
        return 0;
    }

    uint32_t crc = 0xEDB88320u;

    /* Each byte goes into the register's high byte, then through eight shifts. */
    for (uint32_t i = 0; i < size; ++i) {
        crc ^= (uint32_t)data[i] << 8;

        /* One shift a bit, the polynomial folded in when the high bit leaves. */
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000u) ? (crc << 1) ^ 0x1F45u : crc << 1;
        }
    }

    return crc & 0xFFFFu;
}

/* The section of `size` bytes at `section`: its chunks walk to their end inside it, and its data's
 * size and checksum are the game's (a stored 0 always fails). */
static inline int openrac_save_section_ok(const uint8_t* section, uint32_t size, uint32_t limit) {
    const uint32_t data = openrac_save_u32(section);
    const uint32_t crc = openrac_save_u32(section + 4);

    /* The data's size must fill the section, and its stored checksum must match a fresh one. */
    if (data + 8u != size || crc == 0 || openrac_save_crc16(section + 8, data, limit) != crc) {
        return 0;
    }

    uint32_t at = 8;

    /* The walk reads chunk heads while a whole one still fits in the section. */
    while (at + 8u <= size) {
        const int32_t id = (int32_t)openrac_save_u32(section + at);
        const uint32_t bytes = openrac_save_u32(section + at + 4);

        /* The end chunk must be empty and close the section exactly. */
        if (id == -1) {
            return bytes == 0 && at + 8u == size;
        }

        /* A chunk that runs past the section makes the save broken. */
        if (bytes > size - at - 8u) {
            return 0;
        }

        at += 8u + ((bytes + 3u) & ~3u);
    }

    return 0;
}

/* Chunk `id` of the section: its bytes and size, NULL for none. The section is one
 * openrac_save_section_ok took. */
static inline const uint8_t* openrac_save_chunk(
    const uint8_t* section, uint32_t size, int32_t id, uint32_t* bytes_out
) {
    uint32_t at = 8;

    /* The walk reads chunk heads while a whole one still fits in the section. */
    while (at + 8u <= size) {
        const int32_t cid = (int32_t)openrac_save_u32(section + at);
        const uint32_t bytes = openrac_save_u32(section + at + 4);

        /* The end chunk, or one running past the section, means the chunk asked for is absent. */
        if (cid == -1 || bytes > size - at - 8u) {
            return NULL;
        }

        /* This is the chunk asked for. */
        if (cid == id) {
            *bytes_out = bytes;
            return section + at + 8;
        }

        at += 8u + ((bytes + 3u) & ~3u);
    }

    return NULL;
}

/* Returns 1 when the file's size, its two section sizes and its global section are the game's. */
static inline int openrac_save_head_ok(
    const uint8_t* save, uint32_t size, const openrac_save_sizes* game
) {
    return save != NULL && size == 8u + game->global_size + game->levels * game->level_size
           && openrac_save_u32(save) == game->global_size
           && openrac_save_u32(save + 4) == game->level_size
           && openrac_save_section_ok(save + 8, game->global_size, game->global_size);
}

/* Whether `save` is a whole save the game would load: the two sizes and every section's chunks and
 * checksum. */
static inline int openrac_save_whole(
    const uint8_t* save, uint32_t size, const openrac_save_sizes* game
) {
    /* A save whose sizes or global section fail is not whole. */
    if (!openrac_save_head_ok(save, size, game)) {
        return 0;
    }

    /* Each of the level sections must be sound too. */
    for (uint32_t i = 0; i < game->levels; ++i) {
        const uint8_t* section = save + 8u + game->global_size + i * game->level_size;

        /* One broken level section makes the whole save broken. */
        if (!openrac_save_section_ok(section, game->level_size, game->global_size)) {
            return 0;
        }
    }

    return 1;
}

/* The word chunk `id` starts with, into `value`: 0 when there is no such chunk of at least a
 * word. */
static inline int openrac_save_word(
    const uint8_t* global, const openrac_save_sizes* game, int32_t id, int32_t* value
) {
    uint32_t bytes = 0;
    const uint8_t* at = openrac_save_chunk(global, game->global_size, id, &bytes);

    /* A chunk too short holds no word. */
    if (at == NULL || bytes < 4) {
        return 0;
    }

    *value = (int32_t)openrac_save_u32(at);

    return 1;
}

#endif /* OPENRAC_SAVE_SECTIONS_H */
