/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Counts a player's time down.
 * A teleporter keeps a time and a goal for each of ten players. A room has 24: rows 10 to 19 and 20 to 23 are in two
 * more copies of its variables, as a jump pad's are (overlay_4B04F8.c). */
void func_L41_003DEA10(Moby *moby, Hero *other) {
    Vars *vars;
    s32 idx;
    s32 slot;
    s32 neg;
    s32 i;
    s32 k;
    u8 *p;

    idx = other->player_index;
    vars = (Vars *)moby->pvar;
    slot = -1;
    if (other->is_local != 0) {
        slot = other->methods->get_player_index(other);
    }
    if (slot != -1) {
        f32 *t = &(&D_002224E0)[slot];
        if (*t > 0.0f) {
            *t -= 0.05f;
            if (*t < 0.0f) {
                *t = 0.0f;
            }
        }
    }
    if ((idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10] == 0) {
        return;
    }
    neg = 0;
    moby->update_dist = 0xFF;
    if ((idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10] < 0) {
        neg = 1;
        (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10] = -(idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10];
    }
    if (D_0021DDB8 % 10 == 0) {
        if (neg) {
            for (k = 99; k >= 0; k--) {
                func_L01_003DA310(other->position, 1.0f);
            }
        } else {
            for (k = 99; k >= 0; k--) {
                func_L01_003DA480(other->position, 1.0f);
            }
        }
    }
    for (i = 0; i < ((60 - (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10]) / 8) * 0.5f; i++) {
        func_L01_003DA5D8(other->position, 1.0f - (60.0f - (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10]) / 60.0f * 0.75f);
    }
    if (func_004534D0(&(idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10]) != 0) {
        if (slot != -1 && !neg) {
            f32 *t = &(&D_002224E0)[slot];
            *t = 0.6f;
        }
        if (!neg && other->is_local != 0 && (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->target[idx % 10] != -1) {
            p = D_00222794 + ((idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->target[idx % 10] << 8);
            if (p != NULL && func_L41_003DF570(p, idx) == 0) {
                func_L41_003DF528(p, idx);
            }
        }
        (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->target[idx % 10] = -1;
    }
    if (neg && (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10] == 0x37 && slot != -1) {
        (&D_002224E0)[slot] = 0.6f;
    }
    if (neg) {
        (idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10] = -(idx / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + idx / 10 - 1) << 9)))->timer[idx % 10];
    }
}
