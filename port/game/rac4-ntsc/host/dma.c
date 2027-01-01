/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's two sends to the console's vector and drawing hardware. Neither goes anywhere: the
 * VU0 programs a chain on VIF0 would load are native functions (vu0_programs.c, trig.c), and a frame
 * is handed over as a recording (screen.c), so no list reaches the drawing channel.
 */
#include "openrac/guest.h"

/* 0x004E7450: the VU0 programs of the chain at `chain` loaded, which the port has as functions. */
void func_004E7450(int chain) {
    (void)chain;
}

/* 0x00139DA0: the library's send. Its two callers, the frame's end (0x004E7708) and the movie player
 * (0x004F03D0), are native. */
int func_00139DA0(gaddr channel, gaddr chain) {
    (void)channel;
    (void)chain;

    return 0;
}
