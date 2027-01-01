/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's save file, read without the game (play.c's save_info and save_check, save_marks.c,
 * and a unit test: port/tests/rac4_save_test.c). It is Up Your Arsenal's container
 * (rac3-pal/host/save_format.h, common/lib/save_sections.h) with other tables: func_00468A78 packs
 * it, func_00468E58 reads a section back, func_00468C38 checks one.
 *
 * The global table is at 0x003D80F0 (29 chunks), the level table at 0x003D82D0 (one chunk, 7009:
 * the level's 0x304 bytes of progress at 0x001F87F0), written 15 times. The global chunks read
 * here: 0 the level the save resumes on (0x0021DE10), 39 the progress block (0x00171B40: its first
 * word the bolts, the byte at +0x26 the challenge mode count the slot list shows), 3 the play time
 * (0x0021DE70) in ticks: the slot list (func_004CAA50) shows seconds as ticks / 60. The sizes are
 * the tables' sums (func_00468B40), read from the NTSC-U program; no save has been seen yet. */
#ifndef OPENRAC_RAC4_SAVE_FORMAT_H
#define OPENRAC_RAC4_SAVE_FORMAT_H

#include <stdint.h>

#include "../../common/lib/save_sections.h"
#include "rac4_version.h"

/* The sizes of a level section and the whole file, and the level sections' count; the global
 * section's is the disc's (rac4_version.h). */
#define RAC4_SAVE_LEVEL_SIZE 796u
#define RAC4_SAVE_LEVELS 15u
#define RAC4_SAVE_SIZE (8u + RAC4_SAVE_GLOBAL_SIZE + RAC4_SAVE_LEVELS * RAC4_SAVE_LEVEL_SIZE)
/* The play time's ticks a second (func_004CAA50). */
#define RAC4_SAVE_TICKS_A_SECOND 60
/* The slots, save0.bin to save3.bin (the save screen has four). */
#define RAC4_SAVE_SLOTS 4
/* The story levels' numbers, 1 to 15, and their split-screen copies, 21 to 35. */
#define RAC4_SAVE_LAST_LEVEL 35

/* The global chunks read here: the level, the play time and the progress block. */
#define RAC4_SAVE_CHUNK_LEVEL 0
#define RAC4_SAVE_CHUNK_TIME 3
#define RAC4_SAVE_CHUNK_PROGRESS 39

static const openrac_save_sizes rac4_save_sizes = {
    RAC4_SAVE_GLOBAL_SIZE, RAC4_SAVE_LEVEL_SIZE, RAC4_SAVE_LEVELS
};

/* Whether `save` is a whole save the game would load. */
static inline int rac4_save_whole(const uint8_t* save, uint32_t size) {
    return openrac_save_whole(save, size, &rac4_save_sizes);
}

/* What a save holds: 1 and the fields for a save of a level, 0 otherwise. Reads the sizes and the
 * global section (its checksum too). */
static inline int rac4_save_info(
    const uint8_t* save, uint32_t size, int32_t* level, int32_t* bolts, int32_t* seconds
) {
    int32_t ticks = 0;

    /* A save whose head fails, or one without the three chunks, holds nothing to read. */
    if (!openrac_save_head_ok(save, size, &rac4_save_sizes)
        || !openrac_save_word(save + 8, &rac4_save_sizes, RAC4_SAVE_CHUNK_LEVEL, level)
        || !openrac_save_word(save + 8, &rac4_save_sizes, RAC4_SAVE_CHUNK_PROGRESS, bolts)
        || !openrac_save_word(save + 8, &rac4_save_sizes, RAC4_SAVE_CHUNK_TIME, &ticks)) {
        return 0;
    }

    *seconds = (int32_t)((uint32_t)ticks / RAC4_SAVE_TICKS_A_SECOND);

    return *level > 0 && *level <= RAC4_SAVE_LAST_LEVEL;
}

#endif /* OPENRAC_RAC4_SAVE_FORMAT_H */
