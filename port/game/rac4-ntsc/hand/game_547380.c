/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Sets the score to win and a row of the score display for each team. Its lists of teams have a room of 24 in
 * them: without teams everybody is one (mp/wide.json). */
void func_00547380(void)
{
    s32 i;
    s32 mask;

    if (D_00220E54)
        return;
    D_00220E54 = 1;
    mask = 0x40;
    if (D_L00_0021DFE8->game_mode) {
        mask = 0x200;
        if (D_L00_0021DFE8->game_mode == 3) {
            if (D_0021DFF0->x1D) {
                func_00496FA0((s8)D_0021DFF0->x1D * 30);
            } else if (D_0021DFF0->team_play) {
                s32 counts[24];
                s32 factor;
                s32 largest = 1;
                s32 i;

                func_0011A518(counts, 0, sizeof(counts));
                for (i = 0; i < 10; i++) {
                    if (D_L00_0021DFE8->x104[i] != 0xFF && D_003367B8[i]) {
                        s32 team = ((Pl *)D_003367B8[i])->team;
                        if (++counts[team] > largest)
                            largest = counts[team];
                    }
                }
                factor = largest * 60;
                func_00496FA0(((s8 *)D_0021DFF0)[0x18] * factor);
            } else {
                func_00496FA0(((s8 *)D_0021DFF0)[0x18] * 60);
            }
        } else if (D_0021DFF0->x19) {
            func_00496FA0((s8)D_0021DFF0->x19);
        } else if (D_0021DFF0->x1A) {
            func_00496FA0((s8)D_0021DFF0->x1A);
        }
    }

    {
        s32 i;
        u8 seen[24];
        func_0011A518(seen, 0, sizeof(seen));
        for (i = 0; i < 10; i++) {
            if (D_L00_0021DFE8->x104[i] != 0xFF && D_003367B8[i] &&
                !seen[func_00512748(D_003367B8[i])] && D_003367B8[i][0x266D]) {
                func_00496F78(func_00512748(D_003367B8[i]), D_003367B8[i][0x266D] != 0);
                seen[func_00512748(D_003367B8[i])] = 1;
            }
        }
        for (i = 0; i < 10; i++) {
            if (D_L00_0021DFE8->x104[i] != 0xFF && D_003367B8[i] &&
                !seen[func_00512748(D_003367B8[i])]) {
                func_00496F78(func_00512748(D_003367B8[i]), D_003367B8[i][0x266D] != 0);
                seen[func_00512748(D_003367B8[i])] = 1;
            }
        }
    }
    for (i = 0; i < *D_0021DDA4; i++)
        func_00496E78(i, mask, 1);
}
