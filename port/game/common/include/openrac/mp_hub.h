/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The hub beside a game: the player's sign-in there, its list of game servers, the results it
 * keeps and the ladder over them. A link of its own, which a slow hub never makes the game wait
 * for: connecting is a thread's, everything else is the game thread's. Up Your Arsenal's own copy
 * is in mp_link.c, mp_packets.c, mp_stats.c and mp_front_records.c. */
#ifndef OPENRAC_MP_HUB_H
#define OPENRAC_MP_HUB_H

#include <stddef.h>
#include <stdint.h>

#include "openrac/mp_front.h"
#include "openrac/net_frame.h"

enum openrac_hub_state {
    OPENRAC_HUB_OFF,
    OPENRAC_HUB_CONNECTING,
    OPENRAC_HUB_SIGNING_IN,
    OPENRAC_HUB_READY,
    OPENRAC_HUB_DIRECT, /* the address is a game server's */
    OPENRAC_HUB_LOST,   /* tried again by itself */
    OPENRAC_HUB_REFUSED /* not tried again until opened again */
};

/* What a HELLO says about the game. The strings are kept, not copied. */
typedef struct {
    const char* version; /* The online version sent in HELLO. */
    const char* family;  /* The game family requested in WATCH. */
    int region;          /* 1 PAL, 2 NTSC-U */
    int players;         /* the most of a room */
} openrac_hub_game;

/* A game server the hub lists. */
typedef struct {
    int32_t id;
    char host[254];
    int port, players, games, capacity, modes, flags, admins; /* games -1: it did not say */
    char name[64], region[32], about[200];
} openrac_hub_server;

/* Signs in at `address` (host:port, 7177 without a port) under `name`. Returns 0 for a bad
 * address, or a game with mods that change play. */
int openrac_hub_open(const char* address, const char* name, const openrac_hub_game* game);
void openrac_hub_close(void);
/* Each frame. */
void openrac_hub_tick(void);
enum openrac_hub_state openrac_hub_state(void);
/* The account there, 0 for a guest or none. */
int32_t openrac_hub_account(void);
/* Why it refused, an enum openrac_net_error, and in its words, "" for none. */
int openrac_hub_reason(const char** words);
/* Returns 1 while signing in or within the initial wait for listings, even after the first row. */
int openrac_hub_waits(void);
const openrac_hub_server* openrac_hub_servers(int* count);
/* Whether the hub keeps a ladder over signed results. */
int openrac_hub_index(void);
/* Passes on a result a game server signed. */
void openrac_hub_result(openrac_net_reader signed_result);

/* ---- The ladder (mp_ladder.c) ---- */

/* Who is asked, set each frame. */
typedef struct {
    int (*send)(int packet, const uint8_t* body, size_t size); /* NULL: nobody */
    int32_t account;
    const char* family;
} openrac_ladder_source;

/* The hub as such a source; its send is NULL without a ladder or an account. */
openrac_ladder_source openrac_hub_ladder(void);
void openrac_ladder_use(const openrac_ladder_source* source);
/* A PACKET_STATS of that source, and its refusal of the last question. */
void openrac_ladder_packet(openrac_net_reader body);
void openrac_ladder_refused(void);
/* DO_RANKS, and OPENED and REFRESH of the statistics. Others are left alone. */
void openrac_ladder_command(const openrac_front_command* command);
/* A game ended: what is shown is asked for again. */
void openrac_ladder_changed(void);
/* Asks what is due and fills the statistics and the rankings. */
void openrac_ladder_fill(openrac_front_state* state);

#endif
