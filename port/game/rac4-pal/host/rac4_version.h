/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * What the host C both of Deadlocked's discs share has to know of the disc: PAL's (SCES-53285).
 * rac4-ntsc/host/rac4_version.h is NTSC-U's and says what each is for.
 */
#ifndef OPENRAC_RAC4_VERSION_H
#define OPENRAC_RAC4_VERSION_H

#include "openrac/guest.h"

/* The shared host C is built for PAL's program here. */
#define RAC4_PAL 1
#define RAC4_DISC 1
/* Level 0's 0070B538 tests and sets this byte. Main's glow buffer size is at 00220A5C. */
#define RAC4_LOBBY_DATA 0x00220A6Cu

/* 0x00466780 fills the folder name at 0x001718C8 from sector 1000 (SYSTEM.CNF). */
#define RAC4_SAVE_FOLDER "BESCES-53285RATCHET"
#define RAC4_BOOT_RECORDS "programs/SCES_532.85.records"
/* The size of a save's global section, the sum of its table's chunks (save_format.h). Its chunk 16 is 25,056 bytes, 12 more than NTSC-U's. */
#define RAC4_SAVE_GLOBAL_SIZE 37144u

/* PAL's page (its 0x004BB770) has no progressive scan, so the last row is the seventh. */
#define RAC4_OPTION_ROWS 7
#define RAC4_OPTION_NAMES {0x2347, 0x2348, 0x2349, 0x234A, 0x3503, 0x234B, 0x234D}
#define RAC4_SHOW_PROGRESSIVE() ((void)0)

/* A program was copied into game memory: its data is set to 60 Hz (pal60.c). */
void rac4_program_loaded(int program);

/* A file of `size` bytes was unpacked to `file`: a level's or a mission's instances are set to
 * 60 Hz (pal60.c). */
void rac4_file_unpacked(gaddr file, uint32_t size);

#endif /* OPENRAC_RAC4_VERSION_H */
