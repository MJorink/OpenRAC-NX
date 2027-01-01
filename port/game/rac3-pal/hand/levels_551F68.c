/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A multiplayer trail's start, by hand: the console has the count's reciprocal as a number its compiler
 * rounded, and the division here rounds down. The same C with that number, for the count of the 60 Hz patch
 * (tables/pal60.tsv). */
#include "common.h"
#include "vu0.h"

void func_L39_00551F68(struct Moby *a0) {
    struct SniperBeamVars *st = a0->pvar;
    E_00551F68 *e = (E_00551F68 *)D_L39_003C1020 + st->unk_3A;
    vu0_v4 fwd;
    vu0_v4 up;
    vu0_v4 side;
    s32 count;

    func_0038CF68(&fwd, st, 1.0f);
    *(vu0_q *)&up = 0;
    up.z = 1.0f;
    up.w = 1.0f;
    func_0038CE90(&side, &fwd, &up);
    func_0038CF68(&side, &side, 1.0f);
    func_0038CE90(e->unk_40, &side, &fwd);
    e->unk_30 = *(vu0_q *)&fwd;
    e->start_position = *(vu0_q *)&a0->position;
    vec_add_ab(&e->unk_10, &a0->position, st);
    e->unk_20 = *(vu0_q *)&e->unk_10;
    count = 40;
    e->unk_50 = 1;
    e->count = count;
    e->unk_5C = 0.025f;
    e->unk_58 = 0;
    e->unk_54 = 0;
}
