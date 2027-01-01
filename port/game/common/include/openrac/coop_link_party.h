/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A game for two in step (coop_step.h) over a party of an OpenRAC server: the link (coop_link.h)
 * for a game that has no online play of its own to share a connection with. The first player opens
 * the party and hosts, the second enters it with its code. The server passes their messages on
 * without reading them. A connection that breaks ends the party: nobody comes back to it. */
#ifndef OPENRAC_COOP_LINK_PARTY_H
#define OPENRAC_COOP_LINK_PARTY_H

#include "openrac/coop_link.h"
#include "openrac/match_room.h"

/* The letters of a party's code, and their zero. */
#define COOP_PARTY_CODE 7

struct coop_party {
    const char* server; /* HOST, HOST:PORT or [IPV6]:PORT, of a game server or a hub */
    const char* code;   /* the party to enter; NULL opens one */
    const char* family; /* the game's, as the server keeps games apart: "rac5-60-1" */
    const char* name;   /* what the other player sees, 1 to 32 letters */
    const char* build;  /* this program's, up to 32 letters, for the server's log */
};

enum coop_party_state {
    COOP_PARTY_OFF,
    COOP_PARTY_OPENING, /* a thread looks for the server and enters */
    COOP_PARTY_ENDING,  /* that thread is to give up, and has not yet */
    COOP_PARTY_OPEN,
    COOP_PARTY_FAILED /* coop_link_party_trouble says why */
};

/* Begins to open a party, or to enter the one of `code`, and returns at once. `server` is a game
 * server or a hub: a new party opens at the nearest server that the hub lists, and a code is looked
 * for at each of them. Returns 0 while the last one is COOP_PARTY_ENDING. */
int coop_link_party_begin(const struct coop_party* party);
int coop_link_party_state(void);

/* Leaves the party, or gives up the way there. */
void coop_link_party_close(void);

/* The link once the party is open, NULL before. The seat of this computer is 0 for the one who
 * opened it. A link that ends later stays: here() is 0 then. */
const struct coop_link* coop_link_party_link(void);

/* All of it at once: begins, waits for the end of it, and returns the link, or NULL. */
const struct coop_link* coop_link_party(const struct coop_party* party);

/* The code of the party, "" until it is open. */
const char* coop_link_party_code(void);

/* Why there is no link, for the player; "" while it stands. */
const char* coop_link_party_trouble(void);

/* The same as a number. */
enum openrac_match_room_reason coop_link_party_reason(void);

#endif
