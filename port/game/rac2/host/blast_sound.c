/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: its blasts told to the effects on the sound (openrac_game_sound_blast), as Ratchet &
 * Clank's are (rac1/host/water.c). Every one that hurts goes through coll_process_hit (func_00277F48), which gives the
 * mobys a ball touches its damage; so do shots and swings, whose balls are small. The game's own
 * runs as it is.
 */
#include "game_protos.h"
#include "openrac/game_host.h"

/* Hurts what the ball of `radius` at `position` touches: the ball told, when there is a `record` of
 * the damage, then the game's. Returns how many it touched. */
int func_00277F48(gaddr position, int flags, gaddr owner, gaddr record, float radius) {
    /* Without one it only looks. */
    if (record != 0) {
        openrac_game_sound_blast(position, radius);
    }

    return func_00277F48__game(position, flags, owner, record, radius);
}
