/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's trap for a moby that keeps a whole pose of its own: one `teq $0, $0` in the disc's code, where the console
 * stops. Only the parts of a moby's animation keep poses (func_0046E8A8). */
#include "common.h"

/* The console stops here; the port leaves the joints as they are. */
void func_0046E8A0(void *pose, s32 length) {
    (void)pose;
    (void)length;
}
