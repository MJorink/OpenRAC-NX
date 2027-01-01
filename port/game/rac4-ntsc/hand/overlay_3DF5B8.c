/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Whether a player is on his way.
 * A teleporter keeps a time and a goal for each of ten players. A room has 24: rows 10 to 19 and 20 to 23 are in two
 * more copies of its variables, as a jump pad's are (overlay_4B04F8.c). */
s32 func_L41_003DF5B8(void *arg0, s32 arg1) {
    void *entry;
    void *state;
    s32 result;

    entry = D_00344C38[arg1];
    state = *(void **)((u8 *)arg0 + 0xAC);
    result = 0;
    if (entry != 0) {
        if (*(s32 *)((u8 *)entry + 0x25CC) == 0x66) {
            result = (*(s32 *)((u8 *)entry + 0x1C34) != 0);
        }
        result = (*(s32 *)((u8 *)(arg1 / 10 == 0 ? state : (void *)(0x50760000 + (((((u32)arg0 >> 8) % 640) * 2 + arg1 / 10 - 1) << 9))) + arg1 % 10 * 4 + 0x70) != 0) ? 1 : result;
    }
    return result;
}
