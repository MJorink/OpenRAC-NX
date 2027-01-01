/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked (PAL) at NTSC-U's 60 Hz. The port runs NTSC-U's code wherever PAL's is the same with
 * the numbers of 50 frames a second (trespasser/translator/match/release_rac4.py), so the speeds, rates and tick
 * counts the programs hold as data have to be NTSC-U's too. Each is set as the program comes into
 * game memory, before the game reads it (Up Your Arsenal's is rac3-pal/host/pal60_data.c), and so is
 * each number a level's or a mission's instance file holds, as it is unpacked. The scenes are
 * scene60.c's.
 */
#include <stddef.h>

#include "openrac/guest.h"
#include "pal60_words.h"
#include "rac4_version.h"

/* The options' first word: the frame rate the game counts by, NTSC-U's 0 (60) or PAL's 1 (50).
 * 0x004651C0 sets every step's length by it, and the picture has 448 lines at 50 and 416 at 60. The
 * boot program's data has PAL's; a console's save does too, which the C that reads a save corrects
 * (release/release.json, func_004696E8). */
#define FRAME_RATE 0x00171DB8u

/* Sets NTSC-U's numbers in the data of `program`, an overlay or OPENRAC_OVERLAY_EXE for the boot
 * program, which was just copied in. A word is set only where game memory holds PAL's. */
void rac4_program_loaded(int program) {
    if (program == OPENRAC_OVERLAY_EXE && GREF(int32_t, FRAME_RATE) == 1) {
        GREF(int32_t, FRAME_RATE) = 0;
    }

    for (size_t i = 0; i < sizeof kProgramWords / sizeof kProgramWords[0]; ++i) {
        const Pal60Word* row = &kProgramWords[i];

        /* Every program's words are in the one table. */
        if (row->program == program && GREF(uint32_t, row->at) == row->pal) {
            GREF(uint32_t, row->at) = row->ntsc;
        }
    }
}

/* Whether each of the table's words in the file of `size` bytes at `file` is PAL's. */
static int is_pal_file(gaddr file, uint32_t size) {
    int rows = 0;

    for (size_t i = 0; i < sizeof kFileWords / sizeof kFileWords[0]; ++i) {
        const Pal60FileWord* row = &kFileWords[i];

        if (row->size != size) {
            continue;
        }
        if (GREF(uint32_t, file + row->at) != row->pal) {
            return 0;
        }
        ++rows;
    }
    return rows != 0;
}

/* Sets NTSC-U's numbers in the file of `size` bytes just unpacked at `file`, where it is one of the
 * table's: the discs' instance files are known by their size and by every number they hold. */
void rac4_file_unpacked(gaddr file, uint32_t size) {
    if (!is_pal_file(file, size)) {
        return;
    }
    for (size_t i = 0; i < sizeof kFileWords / sizeof kFileWords[0]; ++i) {
        const Pal60FileWord* row = &kFileWords[i];

        if (row->size == size) {
            GREF(uint32_t, file + row->at) = row->ntsc;
        }
    }
}
