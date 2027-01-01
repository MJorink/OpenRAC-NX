/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A local player has chosen where to go.
 * A teleporter keeps a time and a goal for each of ten players. A room has 24: rows 10 to 19 and 20 to 23 are in two
 * more copies of its variables, as a jump pad's are (overlay_4B04F8.c). */
void func_L41_003DF780(s32 index, u8 *shot, Moby *moby) {
    Vars *vars;
    Hero *player;
    u8 *entry;
    s32 part;
    vu0_q place;

    if (moby != NULL && moby->oclass == 0x10C3) {
        vars = moby->pvar;
        player = func_00510BE8(index);
        if (player != NULL && shot != NULL) {
            entry = NULL;
            if (vars->f1C >= 0) {
                entry = D_00222794 + (vars->f1C << 8);
            }
            part = func_L41_003E06E8((u8 *)moby, shot);
            if (func_L00_006EBFC0(moby, 0x100 + player->player_index) == 0 && player->state != 0x66 && part != -1) {
                place = moby->position;
                raise(&place, vu0_const_x(0x3E4CCCCD));
                func_L41_003DF440(moby, player->player_index, &place, entry != NULL, part, player->moby->yaw);
                vars->prompts &= ~(1 << index);
            }
        }
    }
}
