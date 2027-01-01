/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A campaign's room before and between its games: what the host has chosen, who is ready, and the
 * start that comes for all at once. The players tell each other over the room's control channel;
 * messages whose first byte is COOP_ROOM_FIRST or more are this file's, the others the running
 * game's (coop.c), and those are only kept for it here. The room is a value, so a test has several
 * in one program. Game thread only. */
#ifndef OPENRAC_RAC4_COOP_ROOM_H
#define OPENRAC_RAC4_COOP_ROOM_H

#include <stddef.h>
#include <stdint.h>

#include "coop.h"
#include "mp_client.h"

#define COOP_ROOM_SEATS MP_COOP_MOST
#define COOP_ROOM_FIRST 0x40
/* The seconds between START and the mission. */
#define COOP_ROOM_SECONDS 3
/* The bytes kept for a game that does not take them. */
#define COOP_ROOM_KEPT 0x400000

/* Who may join, as the room shows it. */
enum coop_room_access {
    COOP_ROOM_FRIENDS,
    COOP_ROOM_CODE,
    COOP_ROOM_EVERYONE
};

/* What the host has chosen. */
struct coop_room_plan {
    int level, mission; /* 21 to 35, and the place in the level's list, -1 for none */
    int difficulty;
    int slot;   /* the host's saved game, -1 for a new one */
    int access; /* enum coop_room_access */
};

struct coop_room_seat {
    int32_t session; /* 0: free */
    int away, playing, skin;
    int ready;     /* they said so (coop_room_is_ready), */
    int ready_for; /* for this revision of the plan; -1 for none */
};

struct coop_room_kept {
    struct coop_room_kept* next;
    int from, channel;
    size_t size;
    uint8_t bytes[];
};

struct coop_room {
    struct mp_client* client;
    int in; /* the client's room plays the campaign */
    char code[MP_CODE];
    int own, host; /* seats, -1 before they are known */
    int known;     /* the plan has come */
    int revision;  /* of the plan: a new one takes everybody's READY back */
    struct coop_room_plan plan;
    struct coop_room_seat seat[COOP_ROOM_SEATS];
    int skin;
    int playing;      /* this player is in the game */
    int64_t starts;   /* when the count is over, 0 while nothing starts */
    unsigned players; /* the seats that start */
    int start;        /* the start is due: coop_room_take_start */

    struct coop_room_kept *first, *last;
    size_t kept;
};

void coop_room_init(struct coop_room* r);
/* `client` may be NULL, and is another one with each link. */
void coop_room_use(struct coop_room* r, struct mp_client* client);
/* A room of this player's own is asked for: the plan it opens with. */
void coop_room_plan_new(struct coop_room* r, const struct coop_room_plan* plan);

/* Each frame. */
void coop_room_tick(struct coop_room* r, int64_t now);
/* A message of the room (mp_events.coop). */
void coop_room_message(
    struct coop_room* r, int from, int channel, const uint8_t* body, size_t size, int64_t now
);

/* The host's choice. Returns 0 for anybody else, and once it starts. */
int coop_room_change(struct coop_room* r, const struct coop_room_plan* plan);
/* In a room whose game runs, READY asks to come back into it. */
void coop_room_ready(struct coop_room* r, int ready);
void coop_room_skin(struct coop_room* r, int skin);
/* The campaign's number of the look that a multiplayer skin's number stands for, 0 for Ratchet as the
 * campaign dresses him, -1 for a skin that only matches have. */
int coop_room_look(int skin);
/* Whether the player of `seat` is ready for the plan as it is now. */
int coop_room_is_ready(const struct coop_room* r, int seat);
/* Whether the host may start: everybody else is ready. Alone he may too. */
int coop_room_can_start(const struct coop_room* r);
int coop_room_start(struct coop_room* r, int64_t now);
/* Milliseconds until it starts, -1 while it does not. */
int coop_room_countdown(const struct coop_room* r, int64_t now);
/* The start, once: what the game is to play. */
int coop_room_take_start(struct coop_room* r, struct rac4_coop_plan* out);
/* This player's game is over, or never began, and the room is still there. */
void coop_room_ended(struct coop_room* r);

/* The seats whose players are linked, a bit each. */
unsigned coop_room_here(const struct coop_room* r);
/* The seats that somebody has, away or not. */
unsigned coop_room_seated(const struct coop_room* r);
/* The next message for the game: its size, 0 for none. `bytes` has room for MP_COOP_STATE_MOST. */
size_t coop_room_receive(struct coop_room* r, int* from, int* channel, uint8_t* bytes);

#endif
