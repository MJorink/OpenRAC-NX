/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Live scoreboard from the same mode arrays as func_L39_005DF510 on both discs. */
#include "mp_score_hud.h"

#include <rac3_version.h>

#include "mp_hud_panel.h"
#include "mp_teams.h"
#include "mp_wide.h"
#include "openrac/game_host.h"

#define SCORE_SETTINGS RAC3_MADDR(0x00241640u)

/* CTF credits both captures and returns. The other modes subtract suicides from kills. */
static void read_points(mpui_score* row, int flags) {
    const int slot = row->slot;

    if (flags) {
        uint8_t captures = 0, saves = 0;

        rac3_mp_wide_mode_copy(0x48u, slot, 1, &captures, 1);
        rac3_mp_wide_mode_copy(0x50u, slot, 1, &saves, 1);
        row->score = captures;
        row->deaths = saves;
        return;
    }

    int16_t pair[2] = {0}, suicides = 0;

    rac3_mp_wide_mode_copy(0x18u, slot, 1, (uint8_t*)pair, 1);
    rac3_mp_wide_mode_copy(0x198u, slot, 1, (uint8_t*)&suicides, 1);
    row->score = pair[0] - suicides;
    row->deaths = pair[1];
}

/* Names in settings are sixteen bytes, including a possible missing terminator. */
static void copy_names(MpBoard* board) {
    for (int i = 0; i < board->rows.player_count; ++i) {
        const int slot = board->rows.players[i].slot;
        const gaddr name = rac3_mp_wide_settings(0, slot);
        if (rac3_mp_wide_readable(name, 16)) {
            mp_board_name(board, i, G(name), 16);
        }
    }
}

int mp_score_read(int local, MpBoard* board) {
    const gaddr gs = GREF(gaddr, SCORE_SETTINGS);

    if (!rac3_mp_wide_readable(gs, 0x19Eu) || !mp_panel_scores(local)) {
        return 0;
    }

    board->teams = GREF(uint8_t, gs + 0x19Du) != 0;
    const int mode = GREF(int32_t, gs + 0x180u);

    board->flags = mode == 1;
    mpui_score players[MPUI_SCORE_LIMIT];
    int count = 0;
    const int slots = rac3_mp_wide_slots();
    const unsigned teams = (unsigned)rac3_team_count(mode, slots);

    for (int slot = 0; slot < slots && slot < MPUI_SCORE_LIMIT; ++slot) {
        const gaddr hero = rac3_mp_wide_player(slot);

        if (!rac3_mp_wide_readable(hero, 0x254Cu)) {
            continue;
        }

        const int team = GREF(int32_t, hero + 0x2548u);

        /* The page size limits players drawn together, independently of the team number. */
        if (board->teams && (unsigned)team >= teams) {
            continue;
        }

        mpui_score* row = &players[count++];

        *row = (mpui_score){slot, team, 0, 0};
        read_points(row, board->flags);
    }

    if (!count) {
        return 0;
    }

    board->pages = (unsigned)(count + MPUI_PAGE_SIZE - 1) / MPUI_PAGE_SIZE;
    board->page = mp_board_page(board->pages);
    board->rows = mpui_live_board(players, count, board->teams, board->page, board->flags);
    copy_names(board);

    return board->rows.player_count != 0;
}
