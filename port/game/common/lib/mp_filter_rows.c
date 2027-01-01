/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The filters' and the host rules' names and values, saved with the port's options. */
#include "mp_filter_rows.h"

#include <stddef.h>
#include <stdio.h>

#include "openrac/game_host.h"

static void option_key(char key[40], int host, int row) {
    snprintf(key, 40, "game_%s_filter_%d", host ? "host" : "list", row);
}

/* Menu labels and millisecond limits use the same order. */
static const int limits[] = {0, 50, 75, 100, 125, 150, 200, 250, 300, 400, 500};

/* Nonzero in a game whose running matches take new players. */
static int late_offered;

void mp_filter_offer_late(void) {
    late_offered = 1;
}

int mp_filter_count(int host) {
    return host && !late_offered ? MP_FILTER_LATE : MP_FILTER_COUNT;
}

const char* mp_filter_name(int host, int row) {
    static const char* const labels[] =
        {"Input",
         "Windows",
         "Linux",
         "macOS",
         "Android",
         "Other platforms",
         "Highest ping",
         "Trusted only",
         "Voice",
         "Blocked players",
         "Hide locked",
         "Hide full",
         "Joinable only"};

    if (host && row == MP_FILTER_LOCKED) {
        return "Hidden game";
    }

    if (host && row == MP_FILTER_FULL) {
        return "Remove idle players";
    }

    if (host && row == MP_FILTER_LATE && late_offered) {
        return "Join during a match";
    }

    return (unsigned)row < (unsigned)mp_filter_count(host) ? labels[row] : NULL;
}

const char* mp_filter_value(int host, int row, int choice) {
    static const char* const inputs[] =
        {"All", "Pads and touch", "Keyboard and mouse only", "Pads only", "Touch only"};
    static const char* const ping[] =
        {"Any",
         "50 ms",
         "75 ms",
         "100 ms",
         "125 ms",
         "150 ms",
         "200 ms",
         "250 ms",
         "300 ms",
         "400 ms",
         "500 ms"};
    static const char* const voice[] = {"Off", "On", "Team only"};

    if (!mp_filter_name(host, row) || choice < 0) {
        return NULL;
    }

    if (row == MP_FILTER_INPUT) {
        return choice < (host ? 3 : 5) ? inputs[choice] : NULL;
    }

    if (row == MP_FILTER_PING) {
        return (size_t)choice < sizeof limits / sizeof *limits ? ping[choice] : NULL;
    }

    if (row == MP_FILTER_VOICE && host) {
        return choice < 3 ? voice[choice] : NULL;
    }

    if (choice > 1) {
        return NULL;
    }

    if (row == MP_FILTER_BLOCKS) {
        return choice ? (host ? "Keep out" : "Hide games") : "Allow";
    }

    if (!host && row == MP_FILTER_VOICE) {
        return choice ? "On only" : "Any";
    }

    return choice ? "Yes" : "No";
}

int mp_filter_choice(int host, int row) {
    if (!mp_filter_name(host, row)) {
        return -1;
    }

    char key[40];

    option_key(key, host, row);
    int fallback = (row >= MP_FILTER_WINDOWS && row <= MP_FILTER_OTHER) || row == MP_FILTER_BLOCKS;

    if (host && row == MP_FILTER_VOICE) {
        fallback = !!openrac_game_option("game_voice", 0);
    }

    /* A match takes new players unless its host turned that off. */
    if (host && row == MP_FILTER_LATE) {
        fallback = 1;
    }

    const int current = openrac_game_option(key, fallback);

    return mp_filter_value(host, row, current) ? current : fallback;
}

int mp_filter_platforms(int host) {
    int mask = 0;

    for (int i = 0; i < 5; i++) {
        mask |= mp_filter_choice(host, MP_FILTER_WINDOWS + i) << i;
    }

    return mask ? mask : 31;
}

int mp_filter_ping(int host) {
    return limits[mp_filter_choice(host, MP_FILTER_PING)];
}

int mp_filter_step(int host, int row, int by) {
    int choice = mp_filter_choice(host, row);

    if (choice < 0 || !by) {
        return 0;
    }

    if (choice && row >= MP_FILTER_WINDOWS && row <= MP_FILTER_OTHER
        && mp_filter_platforms(host) == (1 << (row - MP_FILTER_WINDOWS))) {
        return 0;
    }

    int count = 1;

    while (mp_filter_value(host, row, count)) {
        count++;
    }

    char key[40];

    option_key(key, host, row);
    choice = (choice + count + (by > 0 ? 1 : -1)) % count;
    openrac_game_set_option(key, choice);

    return 1;
}
