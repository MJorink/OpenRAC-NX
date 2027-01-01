/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A helper of func_L39_00537B28 (its own file's) with the 60 Hz number of tables/pal60.tsv. The function's other
 * numbers are in its literals (pal60_c.tsv), which has no row for a helper. */
#include "common.h"

/* Lets go of what the object holds: its effect ends, it stops falling, and unk_34 counts 120 frames (100 at 50 Hz)
 * from there. */
static __inline__ void detach_00537B28(struct Moby* moby, MineShotVarsMp* vars) {
    moby->state = 1;
    if (vars->slot != -1) {
        struct SoundSlot* effect = (struct SoundSlot*)(D_001FE020 + vars->slot * 128);

        if (effect->owner == moby && effect->state != 0) {
            func_L39_005F3088(vars->slot);
        }
    }
    vars->slot = -1;
    vars->unk_34 = 120;
    vars->vel.z = 0.0f;
}
