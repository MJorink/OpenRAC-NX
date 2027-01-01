/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A jump pad. It keeps where each of ten players flies to and how fast, and a room has 24: rows 10 to 19 and 20 to 23
 * are in two more copies of its variables, 0x200 bytes each, at 0x50760000 (GUEST_PORT_LOW) by the pad's place in the
 * level's memory. */
void func_L01_004B04F8(Moby *moby) {
    Vars *vars = moby->pvar;

    if (D_0021DDB4 == 2) {
        return;
    }
    switch (moby->state) {
    case 0: {
        s32 i, j;

        moby->draw_dist = 0xFF;
        moby->mode_flags |= 0x100;
        if (D_0021E824[0] == 1) {
            moby->lod_dist = 20;
            moby->metal_dist = 40;
        }
        if (vars->off) {
            vars->height = 0.0f;
        }
        for (i = 0; i < 4; i++) {
            vars->spark_phase[i] = i * 0.25f;
            vars->spark_rate[i] = func_004725D8(D_00221DF0[0], D_00221DF0[1]) * 0.016666668f;
            vars->spark_height[i] = func_004725D8(D_00221DF8[0], D_00221DF8[1]);
        }
        for (j = 0; j < 10; j++) {
            (j / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + j / 10 - 1) << 9)))->turn[j % 10] = (moby->uid + j) % 8;
            (j / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + j / 10 - 1) << 9)))->flying[j % 10] = NULL;
        }
        if (vars->off) {
            func_00473A88(moby, 1, -1);
        } else {
            func_00473A88(moby, 3, -1);
        }
        if (vars->active && (D_0021E824[0] != 0 || D_0021E828 != 1)) {
            func_0046BDD0(moby);
        }
        break;
    }
    case 1:
        if (just_entered(moby)) {
            vars->height = 0.0f;
        }
        if (sounds(moby)) {
            func_004E1AE8(moby->sound_slot);
            moby->sound_slot = -1;
        }
        moby->glow_color = 0x800F0F0F;
        break;
    case 2:
        if (just_entered(moby)) {
            vars->timer = (s32)(vars->delay * 60.0f);
        }
        if (func_L01_005243A8(vars->group) && func_004534D0(&vars->timer)) {
            if (!sounds(moby)) {
                moby->sound_slot = func_004E1F90(0, 4, moby);
            }
            if (moby->in_view) {
                pulse(moby, vars);
                draw(moby);
            }
        } else if (func_L01_00524428(vars->group)) {
            func_00473A88(moby, 3, -1);
        }
        break;
    case 3: {
        s32 drawn;
        s32 i;
        Hero *player;

        if (!sounds(moby)) {
            moby->sound_slot = func_004E1F90(0, 4, moby);
        }
        drawn = 0;
        for (i = 0, player = D_003660F8[0]; i < 10; player = D_003660F8[++i]) {
            if (player) {
                if ((i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->flying[i % 10] == player) {
                    if (player->state == 0x83) {
                        f32 speed = flat_length(*(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->way[i % 10]);
                        f32 far = flat_distance(*(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10], player->position);

                        if (far < 0.5f) {
                            speed = 0.0f;
                        } else if (speed != 0.0f && ahead_of(player->position, *(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10], *(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->way[i % 10]) < 0.0f) {
                            speed = 0.0f;
                        }
                        speed -= (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->slow[i % 10];
                        flat_resize((vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->way[i % 10], speed);
                        player->velocity = vu0_resize_xy(&player->velocity, 0.0f);
                        player->unk_140 = *(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->way[i % 10];
                        player->unk_140 = vu0_set_w(player->unk_140, vu0_w_bits(0));
                    } else {
                        (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->flying[i % 10] = NULL;
                    }
                } else if (player->ground_moby == moby) {
                    if (vars->target_id != -1) {
                        func_L01_004B13B0(moby, (vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10]);
                        player->launch_height = vu0_load_f(&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10].z) - vu0_lane_z(player->position) + 6.0f;
                    } else {
                        player->launch_height = vars->height;
                    }
                    if (D_0021E824[0] == 1 && player->is_local) {
                        func_0045D950(0x29A3, 0x31A, 2);
                    }
                    if (player->state == 0x83 && player->state_frames == 1) {
                        func_004E1F90(1, 0, moby);
                        if (vars->target_id != -1) {
                            f32 radius, slow, angle, far;
                            vu0_q offset;
                            vu0_q *to;

                            if (++(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->turn[i % 10] >= 12) {
                                (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->turn[i % 10] = 0;
                            }
                            angle = D_003B2E00[(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->turn[i % 10]];
                            radius = D_00221E80[(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->turn[i % 10] & 3];
                            offset = vu0_set_xyz(offset, on_circle(angle, radius));
                            *(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10] = vu0_add_xyz(*(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10], offset);
                            far = flat_distance(*(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10], player->position);
                            slow = braking(player->launch_gravity * 0.00027777778f, far, 0.5f, player->launch_height);
                            to = (vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->way[i % 10];
                            put_way(to, player->position, *(vu0_q *)&(i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->target[i % 10], sqrt_asm(2.0f * slow * far));
                            player->velocity = vu0_resize_xy(&player->velocity, 0.0f);
                            (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->slow[i % 10] = slow;
                            (i / 10 == 0 ? vars : (Vars *)(0x50760000 + (((((u32)moby >> 8) % 640) * 2 + i / 10 - 1) << 9)))->flying[i % 10] = player;
                        }
                    }
                }
                if ((u8)shown_to(moby, vars, player, drawn)) {
                    drawn = 1;
                    draw(moby);
                }
            }
        }
        if (moby->in_view) {
            pulse(moby, vars);
        }
        if (vars->group != -1 && func_L01_00524350(vars->group)) {
            func_00473A88(moby, 2, -1);
        }
        break;
    }
    }
}
