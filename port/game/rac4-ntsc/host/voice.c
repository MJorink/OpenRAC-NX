/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's voice. The disc speaks through a USB headset: a codec whose transforms are VU0
 * programs, fed by the IOP's driver. The port's voice is its own (port/voice, docs/port/MP_VOICE.md),
 * as in Up Your Arsenal: the headset is never there, so the codec has nothing to code, and the
 * three functions that start VU0's transforms have no caller left. They are bound so that no stub
 * hides behind them: one that runs all the same says so once and gives silence. */
#include <stdio.h>
#include <string.h>

#include "openrac/guest.h"

int func_001518C8(gaddr request, gaddr reply);
void func_00161E60(void);
void func_00147300(gaddr real, gaddr imaginary, int count);
void func_001473E8(gaddr real, gaddr imaginary, int count);
void func_0014EEB8(gaddr input, gaddr work, int offset, int start, float first, float rate);

/* 0x001518C8, mp_headset_init: no headset (rac3's func_0018E628 in mp_standins.c). */
int func_001518C8(gaddr request, gaddr reply) {
    (void)request;
    (void)reply;
    return -1;
}

/* 0x00161E60, voice_chat_update, each frame of the online play: it moves speech between the headset
 * and DME's voice stream. The port's voice has neither. */
void func_00161E60(void) {
}

static void not_expected(void) {
    static int told;

    if (!told) {
        told = 1;
        fprintf(stderr, "[warning] rac4: the headset's codec ran with no headset\n");
    }
}

/* 0x00147300 and 0x001473E8: the transform of `count` values, in place; the second makes one more. */
void func_00147300(gaddr real, gaddr imaginary, int count) {
    not_expected();

    if (count > 0) {
        memset(G(real), 0, (size_t)count * 4);
        memset(G(imaginary), 0, (size_t)count * 4);
    }
}

void func_001473E8(gaddr real, gaddr imaginary, int count) {
    func_00147300(real, imaginary, count + 1);
}

/* 0x0014EEB8: the envelope's 65 real and 65 imaginary values at the end of `work`. */
void func_0014EEB8(gaddr input, gaddr work, int offset, int start, float first, float rate) {
    (void)input, (void)offset, (void)start, (void)first, (void)rate;
    not_expected();
    memset(G(work), 0, 0x90C);
}
