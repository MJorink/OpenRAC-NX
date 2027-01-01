/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Up Your Arsenal's levels: its blasts told to the effects on the sound (openrac_game_sound_blast), as Ratchet &
 * Clank's are (rac1/host/water.c). Every one that hurts goes through ball_damage (func_L01_003FD378), which gives the
 * mobys a ball touches its damage; so do shots and swings, whose balls are small. The game's own
 * runs as it is. The multiplayer's are not told: there the effects that ask for them are off.
 */
#include "game_protos.h"
#include "openrac/game_host.h"

/* Hurts what the ball of `radius` at `position` touches: the ball told, when there is a `record` of
 * the damage, then the game's. Returns how many it touched. */
int func_L01_003FD378(gaddr position, unsigned int flags, gaddr owner, gaddr record, float radius) {
    /* Without one it only looks. */
    if (record != 0) {
        openrac_game_sound_blast(position, radius);
    }

    return func_L01_003FD378__game(position, flags, owner, record, radius);
}
