/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A teleporter, once a frame.
 * A teleporter keeps a time and a goal for each of ten players. A room has 24: rows 10 to 19 and 20 to 23 are in two
 * more copies of its variables, as a jump pad's are (overlay_4B04F8.c). */
void func_L41_003DF978(Moby *moby) {
    Vars *vars = moby->vars;

    if (moby->age < 0x7FFD) {
        moby->age++;
    }
    switch (moby->state) {
    case 0: {
        f32 height;
        s32 i;

        if (D_0021DFF0[0x11] == 0) {
            func_0046BDD0(moby);
            return;
        }
        func_L01_006B3D48(moby, -1, 1);
        vars->f40 = 0;
        vars->team = 10;
        for (i = 0; i < 10; i++) {
            (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->timer[i % 10] = 0;
            (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10] = -1;
        }
        if (D_0021E694 == 1) {
            moby->flags.part.color = (moby->flags.part.color & 0xD7FF) | 0xD000;
        }
        vars->prompts = 0;
        height = func_00473FE8(moby->position, 0, 0, 1.0f, 32.0f);
        if ((u8)is_below(moby->position, height)) {
            set_z(&moby->position, height);
            raise(&moby->position, vu0_lit_x(0.2f));
        } else {
            vu0_q from = moby->position;
            vu0_q to = vu0_sub_xyz(from, vu0_scale_xyz(moby->up, vu0_lit_x(2.0f)));

            if (func_00441088(&from, &to, 0x82, 0, 0) != 0) {
                moby->position = D_0023F920;
                raise(&moby->position, vu0_lit_x(0.2f));
            }
        }
        func_00473A88(moby, 1, -1);
        break;
    }
    case 1: {
        s32 team = vars->team;
        u8 *entry = 0;
        s32 i, j;

        moby->flags.part.update_dist = 0x40;
        for (j = 0; j < 10; j++) {
            if (D_00344C38[j] != 0) {
                func_L41_003DEA10(moby, D_00344C38[j]);
            }
        }
        if (IS_HIDDEN(moby)) {
            for (i = 0; i < *D_0021DDA4; i++) {
                Player *player = func_00510BE8(i);

                if (player != 0) {
                    vars->standing[player->slot] = 0;
                }
                if (player != 0 && player->ground == moby && !(player->health <= 0.0f || player->state == 0x39 || player->state == 0x68 || player->state == 0x6A ||
                      player->state == 0x76 || player->state == 0x7A || player->state == 0x7B || player->state == 0x7E ||
                      player->state == 0x7F || player->state == 0x94 || player->state == 0x99 || func_0053F550(player)) && !(is_seated(player, 0x31) & 0xFF) &&
                    player->air_time < 14 && D_003919A8[player->index].kind != 5 && (team == 10 || team == player->team) &&
                    !func_L41_003DF5B8(moby, player->index)) {
                    Board *board = &D_0036D600;

                    if (board->f5F0[player->team] < 2) {
                        func_00496CB0(player->slot, 0x25F9);
                    } else if (!(func_L00_005C8638(player->slot) & 0x10)) {
                        s32 busy;

                        do {
                            busy = player->carried_moby != 0;
                            vars->standing[player->slot] = player;
                        } while (0);
                        if (team == player->team && !busy) {
                            D_003919A8[player->index].kind = 4;
                            D_003919A8[player->index].f8 = 10;
                            clear(&D_003919A8[player->index].f4);
                            func_00496CB0(player->slot, 0x255B);
                            if (player->pad->pressed & 0x10) {
                                s32 part = vars->part;

                                if (part != -1) {
                                    vu0_q place;

                                    if (func_L00_006EBFC0(moby, 0x100 + player->index) != 0) {
                                        break;
                                    }
                                    if (player->state == 0x66) {
                                        break;
                                    }
                                    place = moby->position;
                                    raise(&place, vu0_lit_x(0.2f));
                                    func_L41_003DF440(moby, player->index, &place, entry != 0, part, player->gun->fF8);
                                    vars->prompts &= ~(1 << player->slot);
                                } else if (board->f64 == 0) {
                                    func_L00_0061E5D0(player->slot, 0x10, func_L41_003DF780, func_L41_003DF8B0, 2, moby);
                                    if (func_0047EC78(player->slot) >= 3) {
                                        func_L00_0061E5F0(player->slot, func_0045E038(0x25FA));
                                    }
                                    func_L00_0061E610(player->slot, func_0045E038(0x25F8));
                                    vars->prompts |= 1 << player->slot;
                                }
                                break;
                            }
                        }
                    }
                } else if (player != 0 && ((vars->prompts >> player->slot) & 1)) {
                    if (!(player->ground != 0 && player->ground->class_id == 0x10C3 && !(is_seated(player, 0x31) & 0xFF) &&
                          player->f2DF0 == 0 && (vars->team == 10 || player->team == vars->team) &&
                          D_0036D600.f64 == 0) &&
                        (func_L00_005C8638(player->slot) & 0x10)) {
                        func_L00_0061E630(player->slot);
                        vars->prompts &= ~(1 << player->slot);
                    }
                }
            }
        }
        break;
    }
    }
    if (D_0021E694 == 1 && IS_HIDDEN(moby)) {
        set_team(moby, vars->team);
        func_L01_005A0228(moby, &vars->light, 0xFFA0A0A0, 0x4F505050, 0.104719765f);
    }
}
