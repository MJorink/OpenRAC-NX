/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What Size Matters (NTSC-U) does for the console's hardware and kernel alone.
 */
#include "game_protos.h"
#include "openrac/guest.h"

/* sceSifWriteBackDCache (0x01ED3CD8): the console writes its data cache back
 * before a transfer. The port has one memory for both processors. */
void game_sceSifWriteBackDCache(gaddr start, int size) {
    (void)start;
    (void)size;
}

/* InitAlarm (0x01ED9168) and InitExecPS2 (0x01ED8E68) put code of the library's
 * into the console's kernel, by system calls that write its memory. */
void game_InitAlarm(void) {}

void game_InitExecPS2(void) {}

/* The interrupt of timer 2 (0x01ED9728), which runs the alarms that are due.
 * The port does not run the timer: its scheduler wakes the threads (threads.c),
 * and GetTimerSystemTime is its clock. */
int func_01ED9728(int cause, gaddr argument, gaddr address) {
    static openrac_reach_site site = {"func_01ED9728", "unreachable", "timer 2's interrupt", 0, 0};

    (void)cause;
    (void)argument;
    (void)address;
    openrac_guest_reach(&site);

    return 0;
}
