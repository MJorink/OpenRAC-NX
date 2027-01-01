/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Says whether a team is played, or stands against the only team that is. Without teams a room of 24 has 24. */
static __inline__ s32 team_needed(Vars *vars) {
    s32 needed = 0;
    s32 teams = 0;
    s32 last = 10;
    u8 seen[24];
    s32 i;
    Hero *player;

    func_00453608(seen, 0, sizeof(seen));
    player = D_00344C38[0];
    for (i = 0; i < 10; player = D_00344C38[++i]) {
        if (player != NULL) {
            if (player->team == vars->team) {
                needed = 1;
                break;
            }
            if (!seen[player->team]) {
                teams++;
            }
            seen[player->team] = 1;
            last = player->team;
        }
    }
    if (!needed && teams < 2) {
        switch (last) {
        case 0:
            if (vars->team == 1) {
                needed = 1;
            }
            break;
        case 1:
            if (vars->team == 0) {
                needed = 1;
            }
            break;
        case 2:
            if (vars->team == 3) {
                needed = 1;
            }
            break;
        case 3:
            if (vars->team == 2) {
                needed = 1;
            }
            break;
        }
    }
    return needed;
}
