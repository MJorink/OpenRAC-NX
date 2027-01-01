/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The loader's work at start-up. SCUS_974.65 is a small loader carrying the game WAD-compressed at
 * file offset 0x7080, as the records a level program is made of (Up Your Arsenal's two executables
 * are the same, rac3-pal/host/exec.c). The extractor unpacks them when the disc is set up
 * (tools/openrac_common/disc_files.py); here they are copied to their addresses
 * (common/lib/program_records.c). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/lib/program_records.h"
#include "openrac/guest.h"
#include "rac4_version.h"

#define CRT0 0x001574E8u

void rac4_load_boot_program(void);

/* Copies the boot program's records to their addresses. Ends the port without them. */
void rac4_load_boot_program(void) {
    uint32_t first = 0;

    /* The game's own entry has to be in place. */
    if (openrac_program_load(RAC4_BOOT_RECORDS, "rac4") != 0) {
        memcpy(&first, G(CRT0), sizeof first);
    }

    if (first == 0) {
        fprintf(stderr, "rac4: %s holds no game (not Deadlocked's?)\n", RAC4_BOOT_RECORDS);
        exit(1);
    }

    rac4_program_loaded(OPENRAC_OVERLAY_EXE);
}
