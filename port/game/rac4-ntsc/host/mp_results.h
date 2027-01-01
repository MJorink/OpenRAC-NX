/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The last match as the game counted it: match_results (0x001E0D78), which match_finish
 * (0x00544548) fills on every console from the host's CHANNEL_MATCH_STATE. */
#ifndef OPENRAC_RAC4_MP_RESULTS_H
#define OPENRAC_RAC4_MP_RESULTS_H

#include <stdint.h>

#include "mp_protocol.h"

struct mp_result_player {
    int slot, team, won;
    int local;       /* of this console */
    int32_t account; /* -1: a second player of a console */
    int score, kills, deaths, suicides;
    int captures; /* flags or nodes, as the mode has them */
    int seconds;  /* on the hill, or as the juggernaut */
    char name[16];
};

struct mp_results {
    int mode, teams, seconds;
    int winning_team, winning_slot; /* -1: none, a draw */
    int count;
    int team_score[MP_ROOM_MAX]; /* -1: nobody was in it */
    struct mp_result_player player[MP_ROOM_MAX];
};

/* Copies the results, best first. Returns the players in them, 0 before the first match. */
int rac4_mp_results(struct mp_results* out);

#endif
