/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * What the host C both of Deadlocked's discs share has to know of the disc, besides functions and
 * addresses: NTSC-U's (SCUS-97465). Those are written plainly in the shared C, and PAL's build
 * rewrites them (trespasser/translator/match/release_rac4.py); the PAL disc's own copy of this header is
 * rac4-pal/host/rac4_version.h, first on its program's include path.
 */
#ifndef OPENRAC_RAC4_VERSION_H
#define OPENRAC_RAC4_VERSION_H

#include "openrac/guest.h"

/* The disc, as a server knows it: 1 PAL, 2 NTSC-U. */
#define RAC4_DISC 2
/* Level 0's lobby-ready byte (00707778). Main's glow buffer size shares this address only on NTSC-U. */
#define RAC4_LOBBY_DATA 0x002209BCu
/* The game's folder on the memory card, as its loader writes it. */
#define RAC4_SAVE_FOLDER "BASCUS-97465RATCHET"
/* The size of a save's global section, the sum of its table's chunks (save_format.h). */
#define RAC4_SAVE_GLOBAL_SIZE 37132u
/* The program's records on the disc (host/boot_program.c). */
#define RAC4_BOOT_RECORDS "programs/SCUS_974.65.records"

/* The audio and video page (0x004BA958): the rows' names from the top, and what shows the
 * progressive scan's value, the row before the last. */
#define RAC4_OPTION_ROWS 8
#define RAC4_OPTION_NAMES {0x2347, 0x2348, 0x2349, 0x234A, 0x3503, 0x234B, 0x234C, 0x234D}
#define RAC4_OPTION_PROGRESSIVE 6
int func_004BA3B0(int by);
#define RAC4_SHOW_PROGRESSIVE() func_004BA3B0(0)

/* What is left to do when a program was copied into game memory (its overlay, or
 * OPENRAC_OVERLAY_EXE for the boot program): PAL's data is set to 60 Hz. */
static inline void rac4_program_loaded(int program) {
    (void)program;
}

/* What is left to do when a file of `size` bytes was unpacked to `file` (wad.c): the numbers of
 * PAL's level files are set to 60 Hz. */
static inline void rac4_file_unpacked(gaddr file, uint32_t size) {
    (void)file;
    (void)size;
}

#endif /* OPENRAC_RAC4_VERSION_H */
