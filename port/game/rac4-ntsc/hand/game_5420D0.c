/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Counts the players and the teams at the start of a match. Its list of teams has a room of 24 in it: without
 * teams everybody is one (mp/wide.json). */
void func_005420D0(void) {
    u8 seen[25];
    void **p;
    void *e;
    s32 i;

    func_0011A518((void *)seen, 0, sizeof(seen));

    for (i = 0, p = D_003367B8; i < 10; p++, i++) {
        e = *p;
        if (e != 0) {
            D_00354630.hero_count++;
            if (((Entity *)e)->team < 25 && seen[((Entity *)e)->team] == 0) {
                D_00354630.present_team_count++;
                seen[((Entity *)e)->team] = 1;
            }
        }
    }
}
