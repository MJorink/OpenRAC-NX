/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a game server says and takes beside the game itself, the same in every game: its staff and
 * their acts (mp_staff.c), and its notices, its own pages, its lobby's password, the invitations
 * between its players and everybody's ping (mp_server.c). A game gives its link once, hands over
 * the packets it has no use for, and shows what the functions here return. Game thread only.
 *
 * Up Your Arsenal's own copies are mp_admin.c, mp_filters.c, mp_match.c and mp_connection.c. */
#ifndef OPENRAC_MP_SERVER_H
#define OPENRAC_MP_SERVER_H

#include <stddef.h>
#include <stdint.h>

#include "openrac/mp_evidence.h"
#include "openrac/net_frame.h"

/* A game's link to its server. The game keeps the fields right; nothing here changes them. */
typedef struct {
    /* Sends one packet, `body` after its number. Returns 0 when the link cannot take it now. */
    int (*send)(int packet, const uint8_t* body, size_t size);
    const char* family; /* the games kept together, "rac4-60-1" */
    int32_t session;
    int ready;  /* logged in */
    int secure; /* over TLS */
    int admin;  /* the server took EXT_ADMIN */
    int features, offer; /* its FEATURE_ and OFFER_ bits */
    int locals;          /* this console's players */
    int in_room, match_started;
    int32_t host; /* the room's, 0 outside one */
    const char* code; /* the room's, "" outside one */
} openrac_server_link;

/* The link everything here speaks over; NULL before the first. The pointer is kept. */
void openrac_server_use(const openrac_server_link* link);

/* A connection opened: nothing of the last one is known any more. */
void openrac_server_opened(void);
/* The login went through. */
void openrac_server_ready(void);
/* Each frame. */
void openrac_server_tick(void);
/* Takes a packet of the server. Returns 0 for one that belongs to somebody else. */
int openrac_server_packet(int packet, openrac_net_reader body);

/* The extensions (EXT_*) a HELLO asks for on behalf of these files. */
int32_t openrac_server_extensions(void);

/* ---- Notices ---- */

/* A message of the server's. `action` is what the player may choose there, "" for none. */
typedef struct {
    unsigned id; /* another one for each, 0 for none */
    int kind;    /* 0 plain, 1 a warning, 2 a match, 3 maintenance */
    char text[641];
    char action[32];
} openrac_server_notice;

/* The oldest notice not yet taken. */
const openrac_server_notice* openrac_server_first_notice(void);
void openrac_server_drop_notice(unsigned id);
/* Tells the server that the player chose an action of a page or a notice of its. */
int openrac_server_action(const char* name, int value, const char* text);
/* One of the few lines the server shows in its menus, "" past the last. */
const char* openrac_server_news(int n);
/* The most players of a room there, `most` when it names no less. */
int openrac_server_room_size(int most);

/* ---- The lobby's password ---- */

enum openrac_server_lock {
    OPENRAC_LOCK_OPEN,
    OPENRAC_LOCK_ASKS,    /* a password is due */
    OPENRAC_LOCK_WAITS,   /* one is on its way */
    OPENRAC_LOCK_WRONG,   /* it was not the right one: another may be tried */
    OPENRAC_LOCK_REFUSED  /* too many tries, or no more of them now */
};

enum openrac_server_lock openrac_server_locked(void);
int openrac_server_unlock(const char* password);

/* ---- Other players on the server, and invitations between them ---- */

typedef struct {
    int32_t session;
    uint64_t account;
    char name[33], key[65];
    char game[8]; /* the open game they are in, "" for none this player can enter */
} openrac_server_peer;

typedef struct {
    uint64_t id;
    openrac_server_peer from;
    int seconds_left, players, capacity;
    uint8_t advert[512]; /* the game's own words about it */
    size_t advert_size;
} openrac_server_invitation;

/* Asks for the players here, 64 at most. */
int openrac_server_ask_peers(void);
const openrac_server_peer* openrac_server_peers(int* count);
/* Invites a player into this console's room, or takes them up on theirs. */
int openrac_server_invite(int32_t session);
/* 1 sent, -1 not possible, 0 not answered yet. */
int openrac_server_invited(void);
/* The invitations that are still open, the newest last. */
const openrac_server_invitation* openrac_server_invitations(int* count);
/* Accepting asks for a seat: the server answers with the room's code (openrac_server_granted). */
int openrac_server_answer(uint64_t id, int accept);
int openrac_server_follow(int32_t session);
/* The code of a room this player may enter after answer or follow, once; NULL while it is not here.
 * `revision` is what the join names. */
const char* openrac_server_granted(int32_t* revision);
int openrac_server_granting(void);

/* ---- Times ---- */

/* A player's round trip to the server in milliseconds, -1 unknown. */
int openrac_server_ping(int32_t session);
/* This console's round trip to the room's host, -1 unknown. */
int openrac_server_host_ping(void);

/* ---- Staff (mp_staff.c) ---- */

/* Roles and operations carry the server's numbers. A power is the bit 1u << operation. */
enum {
    OPENRAC_STAFF_PLAYER,
    OPENRAC_STAFF_HOST,
    OPENRAC_STAFF_CREATOR,
    OPENRAC_STAFF_ADMIN,
    OPENRAC_STAFF_OWNER,
    OPENRAC_STAFF_MODERATOR /* above a creator, below an admin */
};

enum openrac_staff_operation {
    OPENRAC_STAFF_KICK,
    OPENRAC_STAFF_MUTE_CHAT,
    OPENRAC_STAFF_MUTE_VOICE,
    OPENRAC_STAFF_BAN_KEY,
    OPENRAC_STAFF_BAN_DEVICE,
    OPENRAC_STAFF_BAN_NETWORK,
    OPENRAC_STAFF_REPORT,
    OPENRAC_STAFF_GRANT,
    OPENRAC_STAFF_REVOKE,
    OPENRAC_STAFF_RENAME,
    OPENRAC_STAFF_TEAM,
    OPENRAC_STAFF_BAN_ADDRESS,
    OPENRAC_STAFF_CLOSE
};

/* The three lists of the staff's pages. */
enum openrac_staff_list {
    OPENRAC_STAFF_REPORTS = 1,
    OPENRAC_STAFF_GAMES,
    OPENRAC_STAFF_BANS
};

#define OPENRAC_STAFF_PAGE 16

/* A row of one of them. Only its own list's fields are filled. */
typedef struct {
    int id, kind, seconds, allowed, reason, accuracy, lines, samples, players, capacity;
    char player[65], author[65], code[7], text[257];
} openrac_staff_row;

/* What was done to this player, or to another of the last acts here. -1 seconds is for ever. */
typedef struct {
    int kind, seconds, game_only, closing;
    char author[65], reason[129], domain[257];
} openrac_staff_sanction;

int openrac_staff_role(int32_t session);
unsigned openrac_staff_powers(int32_t session);
/* The contact key of a player here, "" for one without. */
const char* openrac_staff_key(int32_t session);
/* Whether this player blocked them in the launcher. */
int openrac_staff_blocked(int32_t session);
int openrac_staff_manages(int role); /* an admin or the owner */
int openrac_staff_reviews(int role); /* those, and moderators */
/* A room's host mutes until the game ends: no length is asked for. */
int openrac_staff_game_mutes(void);
/* The longest restriction this player may give in minutes, 0 for any. */
int openrac_staff_limit(void);
/* The ready reasons of a report and of an act, NULL past the last. */
const char* openrac_staff_reason(int index);
/* Who else may get a report, "" for nobody. */
const char* openrac_staff_issuer(void);

/* One act on one player. `team` counts for OPENRAC_STAFF_TEAM alone. Returns 0 when the server gave
 * this player no such power, or the words or the length are not allowed. */
int openrac_staff_act(int32_t session, int operation, int minutes, int team, const char* reason);
int openrac_staff_report(int32_t session, int reason, const char* note, int share);

/* The lists. A count of -1: not here yet, or not for this player. */
int openrac_staff_ask(int list, int page);
int openrac_staff_count(int list, int* page, int* more);
const openrac_staff_row* openrac_staff_item(int list, int index);
int openrac_staff_ask_detail(int id);
const openrac_report_detail* openrac_staff_detail(int id);
int openrac_staff_review(int id, int accept);
int openrac_staff_edit(int id, int minutes, const char* reason);
int openrac_staff_lift(int id, const char* reason);
int openrac_staff_close(const char* code, const char* reason);
int openrac_staff_broadcast(const char* text);

/* The server's answer to the last act: 1 taken, -1 refused, 0 none since this was asked. */
int openrac_staff_answer(void);
/* The last sanctions, newest first, NULL past the last. */
const openrac_staff_sanction* openrac_staff_sanction_at(int index);
/* The last sanction in words. Returns 0 when there is none since this was asked. `closing` tells
 * whether it ended the connection. */
int openrac_staff_sanctioned(char* out, size_t size, int* closing);
/* The team a member of the staff put this console in, once; -1 for none. */
int openrac_staff_team(void);

/* Proof of the lines shown here, for a report. `capture` gets every packet of chat before it is
 * read, `delivered` the line that was shown (0, 0: dropped); `replayed` tells a line shown before. */
void openrac_staff_capture(int packet, openrac_net_reader body);
void openrac_staff_delivered(int32_t sender, int32_t message);
int openrac_staff_replayed(int32_t sender, int32_t message);

/* Between the two files. */
struct openrac_server_frame {
    uint8_t bytes[8000];
    size_t size;
};

const openrac_server_link* openrac_server_link_now(void); /* NULL unless logged in */
void openrac_staff_opened(void);
int openrac_staff_packet(int packet, openrac_net_reader body);

#endif
