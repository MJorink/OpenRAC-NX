/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The kernel library's restart of a dormant thread. The matching C clears the registers saved on the
 * thread's stack in inline assembly, which hostgen leaves out. Written out here. */
#include "common.h"

typedef struct {
    s32 status;
    s32 entry;
    s32 stack;
    s32 stackSize;
    s32 rest[8];
} ThreadStatus_00127AD0;

extern s32 func_001275F0(void); /* whether the interrupts' handler runs */
extern s32 func_0012D420(void); /* interrupts off */
extern s32 func_0012D470(void); /* interrupts on */
extern s32 func_00126AA0(s32 tid, ThreadStatus_00127AD0 *status);
extern s32 func_001269C0(s32 tid, s32 arg); /* starts the thread */

s32 func_00127AD0(s32 tid, s32 arg) {
    ThreadStatus_00127AD0 info;
    s64 *saved;
    s32 r;
    s32 i;

    if (func_001275F0() != 0 || func_0012D420() == 0) {
        return -1;
    }

    r = func_00126AA0(tid, &info);

    if (r < 0) {
        func_0012D470();
        return r;
    }

    if (info.status != 0x10) { /* not dormant */
        func_0012D470();
        return -1;
    }

    /* 40 registers of 16 bytes: all are zero but the argument, and four that keep their low word. */
    saved = (s64 *)(info.stack + info.stackSize - 0x2A0);

    for (i = 0; i < 40; i++) {
        saved[2 * i] = i >= 28 && i < 32 ? *(s32 *)&saved[2 * i] : 0;
        saved[2 * i + 1] = 0;
    }

    saved[8] = arg;
    func_0012D470();
    return func_001269C0(tid, arg);
}
