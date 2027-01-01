/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Its messages from the other consoles.
 * A teleporter keeps a time and a goal for each of ten players. A room has 24: rows 10 to 19 and 20 to 23 are in two
 * more copies of its variables, as a jump pad's are (overlay_4B04F8.c). */
void func_L41_003DF608(void *arg0, s32 *arg1) {
    s32 index;
    u128 data;
    f32 value;
    s32 flag;
    s32 slot;
    s32 other;
    PromptPadVars *state;
    u32 kind;

    kind = *arg1 & 0xF;
    state = *(PromptPadVars **)((u8 *)arg0 + 0xAC);
    if (kind < 10) {
        func_L00_006EC390(arg1, &index, 4);
        func_L00_006EC390(arg1, &data, 0x10);
        func_L00_006EC390(arg1, &value, 4);
        func_L00_006EC390(arg1, &flag, 4);
        func_L00_006EC390(arg1, &slot, 4);
        if ((u32)index < 24 && (u32)slot < 4096 && D_00344C38[index] != 0) {
            func_L41_005F2EE0(D_00344C38[index], &data, D_00222794 + (slot << 8), 0x3E, value);
            D_00344C38[index][0x266E] = flag;
            (index / 10 == 0 ? state : (PromptPadVars *)(0x50760000 + (((((u32)arg0 >> 8) % 640) * 2 + index / 10 - 1) << 9)))->slot_timers[index % 10] = 0x3C;
            (index / 10 == 0 ? state : (PromptPadVars *)(0x50760000 + (((((u32)arg0 >> 8) % 640) * 2 + index / 10 - 1) << 9)))->f98[index % 10] = slot;
            func_L41_003E00A0(arg0, D_00344C38[index]);
        }
    } else if (kind == 10) {
        func_L00_006EC390(arg1, &other, 4);
        if ((u32)other >= 24) {
            return;
        }
        (other / 10 == 0 ? state : (PromptPadVars *)(0x50760000 + (((((u32)arg0 >> 8) % 640) * 2 + other / 10 - 1) << 9)))->slot_timers[other % 10] = -0x3C;
    }
}
