/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Unpacks each skin the players of the next match wear, once, behind the menu's memory. The console has room there for
 * ten of them: those of the players behind the tenth go into the port's own memory (the first 7 MiB of GUEST_PORT_LOW). */
void func_L00_00707A98(void) {
    s32 next = D_0023FFAC.next;
    s32 i;

    for (i = 0; i < 10; i++) {
        Pack *pack = 0;
        s32 kind = D_0021DFE8->kind[i];

        if (i == 10) {
            next = 0x50000000;
        }
        if (D_0021DFE8->slot[i] == D_00172160.local && *D_0021DDA4 == 1) {
            if (D_004B4A80[kind] != 0x251C) {
                pack = D_004D6F10[kind];
                D_004D6F10[kind] = 0;
            }
        } else if (D_0021DFE8->slot[i] != 0xFF) {
            pack = D_004D6F68[kind];
            D_004D6F68[kind] = 0;
        }
        if (pack == 0) {
            D_001DFBF0[i] = 0;
            D_001DFC18[i] = 0;
        } else {
            s32 size, second;

            size = func_00469C40(D_002209C0 + pack->first, next);
            D_001DFBF0[i] = next;
            second = (next + size + 0x3F) & 0xFFFFFFC0;
            size = func_00469C40(D_002209C0 + pack->second, second);
            D_001DFC18[i] = second;
            next = (second + size + 0x3F) & 0xFFFFFFC0;
        }
    }
}
