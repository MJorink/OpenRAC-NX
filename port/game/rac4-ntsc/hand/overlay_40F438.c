/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Takes a team's votes back.
 * A Conquest node keeps each player's vote for its next upgrade, one byte a player for each of the three kinds, ten
 * players a kind. A room has 24: the votes of all of them are at 0x50700000 (GUEST_PORT_LOW, behind the skins of
 * overlay_707A98.c), 32 bytes a kind, 0x60 a node, by the node's place in the level's memory. */
extern void *D_L41_00344C38[]; /* the players' heroes; ten in the game's memory, the rest in the port's */

void func_L41_0040F438(u8 *arg0, s32 arg1, s32 arg2) {
    void **slot = D_L41_00344C38;
    u8 *obj = D_L41_00344C38[0];
    u8 *dst;
    s32 count = 0;

    do {
        if (obj != 0 && *(s32 *)(obj + 0x2F14) == arg1) {
            switch (arg2) {
            case 1:
                dst = &((u8 *)0x50700000)[(((s32)arg0 >> 8) & 0xFFF) * 0x60 + 0 + (*(s32 *)(obj + 0x2F10) & 31)];
                goto clear;
            case 2:
                dst = &((u8 *)0x50700000)[(((s32)arg0 >> 8) & 0xFFF) * 0x60 + 32 + (*(s32 *)(obj + 0x2F10) & 31)];
                goto clear;
            case 3:
                dst = &((u8 *)0x50700000)[(((s32)arg0 >> 8) & 0xFFF) * 0x60 + 64 + (*(s32 *)(obj + 0x2F10) & 31)];
clear:
                *dst = 0;
            }
        }
        slot++;
        count++;
        obj = *slot;
    } while (count < 10);
}
