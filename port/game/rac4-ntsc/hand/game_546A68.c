/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Whether a console has players of two teams. Its list of teams has a room of 24 in it: without teams
 * everybody is one (mp/wide.json). */
void func_00546A68(void) {
    u8 seen[24];
    s32 count = 0;
    s32 groups = 0;
    s32 i;
    s32 j;

    func_0011A518(seen, 0, sizeof(seen));
    D_00172160.eligible = 1;
    for (i = 0; i < 10; i++) {
        if (D_003367B8[i] != 0) {
            Hero *e;
            s32 key;
            s32 grp;
            if (seen[D_003367B8[i]->team] == 0) {
                seen[D_003367B8[i]->team] = 1;
                groups++;
            }
            e = D_003367B8[i];
            count++;
            key = *(s32 *)e->net_player;
            grp = e->team;
            for (j = i + 1; j < 10; j++) {
                if (D_003367B8[j] != 0) {
                    if (*(s32 *)D_003367B8[j]->net_player == key) {
                        if (D_003367B8[j]->team != grp) {
                            D_00172160.eligible = 0;
                            break;
                        }
                    }
                }
            }
        }
    }
    if (D_00172160.eligible == 0 || count < 2 || groups < 2) {
        D_00172160.eligible = 0;
    }
    D_00172160.eligibility_checked = 1;
}
