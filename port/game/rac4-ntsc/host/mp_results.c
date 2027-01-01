/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_results.h. The fields are those that match_finish writes and level 0's results screens
 * (0x0073DA30, 0x0073CD78) read. */
#include <stdlib.h>
#include <string.h>

#include "mp_net.h"
#include "mp_results.h"
#include "mp_wide.h"
#include "openrac/guest.h"
#include "openrac/ps2float.h"

#define RESULTS 0x001E0D78u
#define RESULT_FILLED (RESULTS + 0x00u)
#define RESULT_MODE (RESULTS + 0x08u)
#define RESULT_TIME (RESULTS + 0x10u) /* ms */
#define RESULT_TEAMS (RESULTS + 0x18u)
#define RESULT_TEAM_WON (RESULTS + 0x1Cu)
#define RESULT_PLAYER_WON (RESULTS + 0x20u)
#define TEAM_SCORE 0x60u /* in a row of RESULT_TEAMS */

#define AT(T, table, row) GREF(T, mp_wide_at(WIDE_RESULT_##table, row))

static int better(const void* a, const void* b) {
    const struct mp_result_player *x = a, *y = b;

    if (x->score != y->score) {
        return x->score < y->score ? 1 : -1;
    }

    return x->deaths != y->deaths ? x->deaths - y->deaths : x->slot - y->slot;
}

#define SCORE_KIND 0x0Cu
#define SCORE_END 0x82

void func_00543338(void);
void func_L00_006F7E18__game(gaddr message);

/* 0x006F7E18: the host's scores. The last ones come with the end of the match and take the place of this
 * console's own. A kill that came just before them still waits for the next frame, and would then count on
 * top of them (0x005433E0), so those that wait are counted first. */
void func_L00_006F7E18(gaddr message) {
    if (GREF(uint8_t, message + SCORE_KIND) == SCORE_END) {
        func_00543338();
        mp_dme_finish_scores();
    }

    func_L00_006F7E18__game(message);
}

int rac4_mp_results(struct mp_results* out) {
    float hill[MP_ROOM_MAX] = {0};

    memset(out, 0, sizeof *out);

    if (!GREF(int32_t, RESULT_FILLED)) {
        return 0;
    }

    out->mode = GREF(int32_t, RESULT_MODE);
    out->teams = GREF(int32_t, RESULT_TEAMS) != 0 || out->mode == MODE_CONQUEST
                 || out->mode == MODE_CAPTURE_THE_FLAG;
    out->seconds = GREF(int32_t, RESULT_TIME) / 1000;
    out->winning_team = GREF(int32_t, RESULT_TEAM_WON);
    out->winning_slot = GREF(int32_t, RESULT_PLAYER_WON);

    for (int t = 0; t < MP_ROOM_MAX; t++) {
        out->team_score[t] = -1;
    }

    for (int i = 0; i < mp_wide_result_slots(); i++) {
        struct mp_result_player* p = &out->player[out->count];

        if (!AT(uint8_t, NAMES, i)) {
            continue;
        }

        memcpy(p->name, G(mp_wide_at(WIDE_RESULT_NAMES, i)), sizeof p->name - 1);
        p->slot = i;
        p->team = AT(int32_t, TEAM_OF, i);
        p->local = AT(int32_t, LOCAL, i) != 0;
        p->account = AT(int32_t, ACCOUNTS, i);
        p->score = AT(int32_t, SCORES, i);
        p->kills = AT(int16_t, KILLS, i);
        p->deaths = AT(int16_t, DEATHS, i);
        p->suicides = AT(int16_t, SUICIDES, i);
        /* The page 0x0073CE78 has the nodes and the juggernaut's time in these. */
        p->captures =
            out->mode == MODE_CONQUEST ? AT(uint8_t, BYTE_0, i) : AT(uint8_t, CAPTURES, i);
        p->seconds = openrac_ps2_ftoi(
            out->mode == MODE_JUGGERNAUT ? AT(float, REAL, i) : AT(float, HILL, i)
        );
        p->won = out->teams ? p->team == out->winning_team : p->slot == out->winning_slot;
        out->count++;

        if (!out->teams || p->team < 0 || p->team >= MP_ROOM_MAX) {
            continue;
        }

        int* score = &out->team_score[p->team];
        const int first = *score < 0;

        /* As the disc's own screen adds them up. */
        switch (out->mode) {
            case MODE_CONQUEST:
                *score = GREF(int32_t, mp_wide_at(WIDE_RESULT_TEAMS, p->team) + TEAM_SCORE);
                break;
            case MODE_CAPTURE_THE_FLAG:
                *score = AT(int32_t, TEAM_FLAGS, p->team);
                break;
            case MODE_KING_OF_THE_HILL:
                hill[p->team] = openrac_ps2_add(hill[p->team], AT(float, HILL, i));
                *score = openrac_ps2_ftoi(hill[p->team]);
                break;
            default:
                *score = (first ? 0 : *score) + p->kills - p->suicides;
                break;
        }
    }

    qsort(out->player, (size_t)out->count, sizeof out->player[0], better);

    return out->count;
}
