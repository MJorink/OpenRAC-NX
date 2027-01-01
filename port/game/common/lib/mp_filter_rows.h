/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a player's game list hides and what a host asks of its players: one table for every game,
 * chosen in FIND GAME, CREATE GAME, the online settings and the port's Multiplayer tab. */
#ifndef OPENRAC_MP_FILTER_ROWS_H
#define OPENRAC_MP_FILTER_ROWS_H

/* A list row or host rule. Platform rows toggle membership independently. */
enum {
    MP_FILTER_INPUT,
    MP_FILTER_WINDOWS,
    MP_FILTER_LINUX,
    MP_FILTER_MAC,
    MP_FILTER_ANDROID,
    MP_FILTER_OTHER,
    MP_FILTER_PING,
    MP_FILTER_TRUST,
    MP_FILTER_VOICE,
    MP_FILTER_BLOCKS,
    MP_FILTER_LOCKED,
    MP_FILTER_FULL,
    MP_FILTER_AVAILABLE,
    MP_FILTER_LATE = MP_FILTER_AVAILABLE, /* The host's row here: players join a running match. */
    MP_FILTER_COUNT
};

/* Bit sets on the wire. Card inputs 0-3 are pads, 4 is keyboard and mouse, 5 is touch. */
static inline int mp_filter_inputs(int choice) {
    static const int masks[] = {63, 47, 16, 15, 32};

    return (unsigned)choice < 5 ? masks[choice] : 0;
}

/* List rows hide locked and full games. Their host counterparts set privacy and idle removal. */
int mp_filter_count(int host);
/* Offers the host the rule that players join a running match, for a game whose matches take them. */
void mp_filter_offer_late(void);
/* Read the label of a setting, or NULL past the end. */
const char* mp_filter_name(int host, int row);
/* Read the current choice index, or -1 for an invalid row. */
int mp_filter_choice(int host, int row);
/* Read a choice label, or NULL past the end of this row's choices. */
const char* mp_filter_value(int host, int row, int choice);
/* Step in either direction and save. At least one platform must remain enabled. */
int mp_filter_step(int host, int row, int by);
/* Return the effective platform mask for either page. */
int mp_filter_platforms(int host);
/* Return the round trip limit in milliseconds. Zero means unlimited. */
int mp_filter_ping(int host);

#endif
