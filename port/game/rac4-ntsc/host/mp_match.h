/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A game from its room to its match and back, for the port's own menus: what level 0's lobby did
 * between the create screen and the map (0x0076EDD8, 0x0076EAE8, 0x0076E838, 0x0075C2C8). */
#ifndef OPENRAC_RAC4_MP_MATCH_H
#define OPENRAC_RAC4_MP_MATCH_H

#include <stdint.h>

#include "mp_client.h"

enum mp_match_phase {
    MATCH_NONE,
    MATCH_ENTERING, /* a room is asked for */
    MATCH_SETTINGS, /* in it, without its settings yet */
    MATCH_ASKING,   /* the host was asked for a slot */
    MATCH_STAGING,
    MATCH_STARTING, /* the host has started it; the map comes at the time it named */
    MATCH_PLAYING
};

/* Why a room was not entered or was left: the game's own answers to a join, then the port's. */
enum mp_match_trouble {
    TROUBLE_NONE = 0,
    TROUBLE_FULL = JOIN_ROOM_FULL,
    TROUBLE_THERE = JOIN_ALREADY_THERE,
    TROUBLE_STARTED = JOIN_MATCH_STARTED,
    TROUBLE_REFUSED = JOIN_REFUSED_ACCOUNT,
    TROUBLE_REQUEST = 16, /* the server refused it: rac4_mp_match_reason */
    TROUBLE_NO_ANSWER,
    TROUBLE_KICKED,
    TROUBLE_LINK,
    TROUBLE_START /* the local map never became playable */
};

/* What a player of this console wears and which team is wanted; -1: the game chooses. */
struct mp_match_player {
    int skin, team;
};

/* The disc's rules for a mode (0x001608D0), to be changed and put into the advert. */
void rac4_mp_match_rules(int mode, uint8_t rules[0x58]);

/* Makes or joins a room. Returns 0 when the client's state has no place for it. */
int rac4_mp_match_create(const struct mp_advert* game, const struct mp_match_player* player);
int rac4_mp_match_join(const char* code, const struct mp_match_player* player);
/* The same with filters and a password (mp_client_create2, mp_client_join2). */
int rac4_mp_match_create2(
    const struct mp_advert* game,
    const struct mp_match_player* player,
    const uint8_t* rest,
    size_t size
);
int rac4_mp_match_join2(const struct mp_match_player* player, const uint8_t* rest, size_t size);
/* The same after an invitation, which the server answers with a seat. */
int rac4_mp_match_invited(const struct mp_match_player* player);
void rac4_mp_match_leave(void);

/* Changes a local staging slot. Returns zero for another player's slot or a bad choice. */
int rac4_mp_match_change(int slot, int team, int skin, int ready);
/* Returns whether the host can start alone or with every guest seated and ready. */
int rac4_mp_match_can_start(void);
int rac4_mp_match_start(void);

enum mp_match_phase rac4_mp_match_phase(void);
/* Returns the last trouble once, and the server's reason for a request or start failure. */
int rac4_mp_match_trouble(void);
int rac4_mp_match_reason(void);
/* Seconds until the map, -1 with no start yet. */
int rac4_mp_match_countdown(void);
/* 1 when a match was played since the last time this was asked for with `seen`. */
int rac4_mp_match_played(int seen);

/* Keeps the disc's spawn loop available to older guests while a player is missing. */
void rac4_mp_match_before_update(void);
/* Updates the room and map after each network update, at monotonic time `now_ms`. */
void rac4_mp_match_update_at(int64_t now_ms);

/* Uses the same clock as the network client. */
static inline void rac4_mp_match_update(void) {
    rac4_mp_match_update_at(openrac_net_ms());
}

/* Records a refused seat or game for the next menu. */
void rac4_mp_match_refused(int reason);
/* Keeps a host's kick separate from a room that ended for everyone. */
void rac4_mp_match_out(int kicked);

#endif
