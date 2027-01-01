/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The filters of FIND GAME: the map, the mode, friends and started games are kept for the session,
 * the rest is the table every game shares (mp_filter_rows.h), kept with the port's options. */
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_filter_rows.h"
#include "mp_front.h"
#include "mpui/words.h"

/* Past the shared rows, whose ids are their places and 1. */
enum { FILTER_MAP = 40, FILTER_MODE, FILTER_FRIENDS, FILTER_WAITING, FILTER_SEATS };

#define FILTERS_MOST 24

static int g_map = -1, g_mode = -1, g_friends, g_waiting;
static openrac_front_option g_filters[FILTERS_MOST];

static int standard(int row) {
    return (row >= MP_FILTER_WINDOWS && row <= MP_FILTER_OTHER) || row == MP_FILTER_BLOCKS;
}

static int is_switch(int row) {
    return row != MP_FILTER_BLOCKS && row != MP_FILTER_VOICE && mp_filter_value(0, row, 2) == NULL;
}

static openrac_front_option* add(int* count, int id, int kind, const char* label) {
    openrac_front_option* out = &g_filters[*count < FILTERS_MOST ? (*count)++ : FILTERS_MOST - 1];

    memset(out, 0, sizeof *out);
    out->id = id;
    out->kind = kind;
    out->enabled = 1;
    rac4_front_copy(out->label, sizeof out->label, openrac_say(label));

    return out;
}

void rac4_front_fill_filters(openrac_front_state* state) {
    int count = 0;
    openrac_front_option* map = add(&count, FILTER_MAP, OPENRAC_FRONT_OPTION_CHOICE, "Map");

    rac4_front_copy(
        map->value,
        sizeof map->value,
        g_map < 0 ? openrac_say("maps|Any") : rac4_front_map_name(g_map)
    );

    openrac_front_option* mode = add(&count, FILTER_MODE, OPENRAC_FRONT_OPTION_CHOICE, "Game type");

    rac4_front_copy(
        mode->value,
        sizeof mode->value,
        g_mode < 0 ? openrac_say("Any") : rac4_front_mode_name(g_mode, 0)
    );
    add(&count, FILTER_FRIENDS, OPENRAC_FRONT_OPTION_TOGGLE, "With friends only")->on = g_friends;
    add(&count, FILTER_WAITING, OPENRAC_FRONT_OPTION_TOGGLE, "Hide started games")->on = g_waiting;
    state->filters_on = g_map >= 0 || g_mode >= 0 || g_friends || g_waiting;

    /* It hides nothing: who joins from here is chosen where the games are. */
    openrac_front_option* seats =
        add(&count, FILTER_SEATS, OPENRAC_FRONT_OPTION_CHOICE, "Players on this screen");

    snprintf(seats->value, sizeof seats->value, "%d", rac4_front_seats());

    for (int row = 0; row < mp_filter_count(0); row++) {
        const int choice = mp_filter_choice(0, row);
        const char* value = mp_filter_value(0, row, choice);
        const int toggles = is_switch(row);
        openrac_front_option* out = add(
            &count,
            row + 1,
            toggles ? OPENRAC_FRONT_OPTION_TOGGLE : OPENRAC_FRONT_OPTION_CHOICE,
            mp_filter_name(0, row)
        );

        out->on = toggles && choice == 1;
        rac4_front_copy(out->value, sizeof out->value, value != NULL ? openrac_say(value) : "");
        state->filters_on |= choice != standard(row);
    }

    state->filters = g_filters;
    state->filter_count = count;
}

void rac4_front_filter(int id, int by) {
    if (id == 0) {
        g_map = g_mode = -1;
        g_friends = g_waiting = 0;

        for (int row = 0; row < mp_filter_count(0); row++) {
            for (int guard = 0; guard < 16 && mp_filter_choice(0, row) != standard(row); guard++) {
                mp_filter_step(0, row, 1);
            }
        }
    } else if (id == FILTER_MAP) {
        g_map = (g_map + 1 + by + MP_MAPS + 1) % (MP_MAPS + 1) - 1;
    } else if (id == FILTER_MODE) {
        g_mode = (g_mode + 1 + by + MP_MODES + 1) % (MP_MODES + 1) - 1;
    } else if (id == FILTER_FRIENDS) {
        g_friends = by;
    } else if (id == FILTER_WAITING) {
        g_waiting = by;
    } else if (id == FILTER_SEATS) {
        rac4_front_seats_step();
    } else if (id <= mp_filter_count(0)) {
        /* A switch says what it wants to be; a choice says which way. */
        if (!is_switch(id - 1)) {
            mp_filter_step(0, id - 1, by);
        } else if (mp_filter_choice(0, id - 1) != by) {
            mp_filter_step(0, id - 1, 1);
        }
    }
}

int rac4_front_hides(int map, int mode, int players, int most, int started, int locked, int friends) {
    return (g_map >= 0 && map != g_map) || (g_mode >= 0 && mode != g_mode)
           || (g_friends && !friends) || (g_waiting && started)
           || (mp_filter_choice(0, MP_FILTER_LOCKED) && locked)
           || (mp_filter_choice(0, MP_FILTER_FULL) && players >= most)
           || (mp_filter_choice(0, MP_FILTER_AVAILABLE) && (started || players >= most));
}
