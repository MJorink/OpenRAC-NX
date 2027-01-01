/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A console's options for its hero, for the others to see. By mode and slot, not by a step of ten words, which
 * the port's rows past ten do not have (mp/wide.json). */
void func_L00_006EAA88(Hero *hero) {
    s32 index = hero->player_index;
    Obj *obj = ((Link *)hero->net_player)->obj;
    s32 *out = &obj->data[8];
    s32 i;

    for (i = 0; i < 3; i++) {
        *(s32 *)((char *)&out[i] - 24) = ((s32 (*)[10])D_00171E00)[i][index];
        *(s32 *)((char *)&out[i] - 12) = ((s32 (*)[10])D_00171E78)[i][index];
        out[i] = ((s32 (*)[10])D_00171EF0)[i][index];
    }

    if (obj->time < D_00172160[0x218 / 4] - 0x4b0) {
        obj->time = D_00172160[0x218 / 4];
    }
}
