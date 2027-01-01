/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * A program is a run of records: (address, size, type, entry) and the bytes. Type 1 is code and data,
 * type 8 zeros; the register-use records (0x70000006) load nowhere. The records of one program have
 * the same entry, and the first with another ends it. */
#include "program_records.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"

/* The game's main memory, and a record's head. */
#define RAM_SIZE 0x02000000u
#define HEAD_BYTES 16u

/* Reads the 32-bit word at `p`, which may be unaligned. */
static uint32_t word_at(const uint8_t* p) {
    uint32_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

uint32_t openrac_program_load(const char* path, const char* game) {
    const uint64_t length = openrac_disc_file_size(path);
    uint8_t* image = length <= RAM_SIZE ? (uint8_t*)malloc(length > 0 ? (size_t)length : 1) : NULL;
    uint32_t entry = 0, at = 0;

    /* The records file comes from setting the game up; without it no program can start. */
    if (image == NULL || length == 0 || !openrac_disc_read_file(path, image, length)) {
        fprintf(
            stderr, "%s: %s is not among the disc's files: set the game up again\n", game, path
        );
        free(image);
        return 0;
    }

    const uint32_t size = (uint32_t)length;

    /* The walk stops where a whole head no longer fits. */
    while (size >= HEAD_BYTES && at <= size - HEAD_BYTES) {
        const uint32_t address = word_at(image + at), bytes = word_at(image + at + 4),
                       kind = word_at(image + at + 8);

        /* A record whose bytes run past the file's end is cut short, so the walk ends there. */
        if (bytes > size - at - HEAD_BYTES) {
            break;
        }

        entry = word_at(image + at + 12);

        /* Only code, data and zeros that fit in main memory are copied; other kinds load nowhere. */
        if ((kind == 1u || kind == 8u) && address <= RAM_SIZE && bytes <= RAM_SIZE - address) {
            memcpy(G(address), image + at + HEAD_BYTES, bytes);
        }

        at += HEAD_BYTES + bytes;
    }

    free(image);

    return entry;
}

gaddr openrac_program_entry(gaddr records) {
    return records <= RAM_SIZE - HEAD_BYTES ? word_at((const uint8_t*)G(records + 12u)) : 0;
}

void openrac_program_keep(int overlay, gaddr records, enum openrac_record_layout layout) {
    const gaddr entry = openrac_program_entry(records);
    gaddr at = records;

    /* The walk ends at the first record of another program. */
    while (at <= RAM_SIZE - HEAD_BYTES && openrac_program_entry(at) == entry) {
        const gaddr base = word_at((const uint8_t*)G(at));
        const uint32_t size = word_at((const uint8_t*)G(at + 4u));

        /* A record whose bytes would run past main memory is corrupt, so the walk stops there. */
        if (size > RAM_SIZE - (at + HEAD_BYTES)) {
            break;
        }

        openrac_guest_add_level_program(overlay, base, (const uint8_t*)G(at + HEAD_BYTES), size);
        at += HEAD_BYTES + size + openrac_record_padding(layout, size);
    }
}
