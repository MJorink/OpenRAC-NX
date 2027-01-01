/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Counts the players inside the area, plays their sounds and blends the colour of the area from their teams. Its
 * lists of them have a room of 24 in them (mp/wide.json). */
void func_L41_00444890(Moby *moby) {
    s32 counts[24];
    f32 times[24];
    vu0_q offset;
    HillVars *vars = moby->pvar;
    s32 total = 0;
    s32 teams = 0;
    s32 only;
    s32 i;
    s32 index;
    s32 color;
    s32 inside;
    s32 *colors;
    Hero *player;
    Hero **players;

    func_00453608(counts, 0, sizeof(counts));
    func_00453608(times, 0, sizeof(times));
    for (player = D_00344C38[0], i = 0; i < 10; i++, player = D_00344C38[i]) {
        if (player != 0 && !(player->health <= 0.0f) && player->state != 0x39 && player->state != 0x68
            && player->state != 0x6A && player->state != 0x76 && player->state != 0x7A && player->state != 0x7B
            && player->state != 0x7E && player->state != 0x7F && player->state != 0x94 && player->state != 0x99
            && func_0053F550(player) == 0 && player->vehicle == 0 && !isRiding(player)
            && func_L41_004447E8(player) != 0) {
            inside = func_00472518(&player->position, vars->area.cuboid_index, &offset) != 0;
            if (inside && vars->area.is_round != 0 && lengthSquaredXY(offset) > 1.0f) {
                inside = 0;
            }
            if (inside && moby->state == 4) {
                total++;
                times[i] = 0.016666668f;
                if (counts[player->team] == 0) {
                    teams++;
                }
                counts[player->team]++;
            }
        }
    }
    only = isLone(D_0021DFF0, total, teams);
    if (D_0021DFF0->f2D != 0 || only) {
        players = D_00344C38;
        for (i = 0, player = players[i]; i < 10; i++, player = players[i]) {
            if (player != 0) {
                index = player->player_index;
                if (D_0021DFF0->f2E != 0 && times[index] > 0.0f) {
                    if (player->shield_timer < 2) {
                        s32 level = D_0021DFF0->f2E / 25;

                        player->shield_timer = 2;
                        player->unk_2FB4 = level < 5 ? level : 4;
                    }
                }
                if (player->is_local != 0) {
                    if (times[index] > 0.0f) {
                        if (func_L41_00625CA8(index) <= 0 && D_0036D600.f64 == 0
                            && func_L41_00443B58(moby, index) == 0) {
                            func_L41_00443BA0(moby, index, D_00172160.time);
                        }
                        playSound(moby, vars, player, 4);
                        if (!only) {
                            func_L00_005C98F0(0x29AE, 0x325, 0x708, 2);
                        }
                    } else {
                        noteAway(moby, index);
                        playSound(moby, vars, player, 5);
                    }
                }
            }
        }
    } else {
        Hero *other;
        s32 index;

        player = D_00347AA0;
        for (i = 0, other = player; i < *D_0021DDA4; i++, other = &player[i]) {
            index = other->player_index;
            if (func_L41_00625CA8(index) > 0 && func_L41_00443C18(moby, index) == 0) {
                func_L41_00443C60(moby, index, D_00172160.time);
            }
            playSound(moby, vars, other, 5);
        }
        /* FAKEMATCH: a dead store, no code: it is the base's last mention, so that cse2 keeps the base and its two copies apart. */
        other = player;
    }
    colors = D_00398098;
    color = colors[10];
    if (teams != 0 && (D_0021DFF0->f2D != 0 || only)) {
        s32 team;

        for (team = 0; team < 10; team++) {
            if (counts[team] > 0) {
                f32 share = 1.0f / (f32)teams;

                color = func_00453C68(color, colors[team], share);
                if (teams == 1) {
                    vars->area.team = team;
                }
            }
        }
    }
    vars->area.target_color = color | 0x1F000000;
    vars->area.color = func_00453C68(vars->area.color, vars->area.target_color, 0.05f);
}
