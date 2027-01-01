/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A match with one other computer, as the port's menu offers it: a game that two computers play in
 * step (openrac/coop_step.h) sets openrac_game_match_room, and the menu's Multiplayer tab shows a
 * page to open a room or to enter one by its code. The page asks, the game does; nothing reaches a
 * server before the player asks for it. A game can show the same room in menus of its own, with the
 * functions at the end. Game thread. */
#ifndef OPENRAC_MATCH_ROOM_H
#define OPENRAC_MATCH_ROOM_H

#ifdef __cplusplus
extern "C" {
#endif

/* The letters of a room's code. */
#define OPENRAC_MATCH_ROOM_CODE 6
/* The letters a server makes codes of: no 0, O, 1 or I, which read alike (Server, RoomConstants). */
#define OPENRAC_MATCH_ROOM_LETTERS "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"

enum openrac_match_room_state {
    OPENRAC_MATCH_ROOM_NONE,
    OPENRAC_MATCH_ROOM_OPENING,  /* on the way to the server */
    OPENRAC_MATCH_ROOM_WAITING,  /* the room is open, the other player is not there */
    OPENRAC_MATCH_ROOM_STARTING, /* both are there; the game goes to the match by itself */
    OPENRAC_MATCH_ROOM_PLAYING,
    OPENRAC_MATCH_ROOM_ALONE /* the other player is gone; the match goes on */
};

/* What a text of the view is about, for a game that says it in its own words. */
enum openrac_match_room_reason {
    OPENRAC_MATCH_ROOM_NO_REASON,
    OPENRAC_MATCH_ROOM_NO_SERVER, /* none answers */
    OPENRAC_MATCH_ROOM_NOT_FOUND, /* no room has the code */
    OPENRAC_MATCH_ROOM_FULL,      /* two players are in it already */
    OPENRAC_MATCH_ROOM_UNLIKE,    /* the two programs or their discs differ */
    OPENRAC_MATCH_ROOM_LEFT,      /* the other player did, or closed the room */
    OPENRAC_MATCH_ROOM_BROKEN,    /* the connection to the server */
    OPENRAC_MATCH_ROOM_REFUSED,   /* by the server, for another reason */
    OPENRAC_MATCH_ROOM_MODS,      /* they are on */
    OPENRAC_MATCH_ROOM_ELSEWHERE, /* the game is not where a match can begin */
    OPENRAC_MATCH_ROOM_CLOSING    /* the last room is still being closed */
};

struct openrac_match_room_view {
    enum openrac_match_room_state state;
    int first; /* this player opened the room */
    int other; /* the other player is in it too */
    char code[OPENRAC_MATCH_ROOM_CODE + 1];
    int delay_ms;       /* from a button here to what it does, in the match */
    char why[160];      /* why the last room ended or none opened, "" for no reason to tell */
    const char* cannot; /* why none can be opened now, for the player; NULL: one can */
    enum openrac_match_room_reason reason;   /* `why` */
    enum openrac_match_room_reason obstacle; /* `cannot` */
};

struct openrac_match_room {
    /* What there is to show. */
    void (*look)(struct openrac_match_room_view* out);
    /* Opens a room at `server`, or with `code` enters that one. It takes a while: look says how it
     * goes. */
    void (*open)(const char* server, const char* code);
    /* Leaves the room, or gives up the way there. */
    void (*leave)(void);
};

/* Set by the game before its first step; NULL: no such page. */
extern const struct openrac_match_room* openrac_game_match_room;

/* Whether a room is open or on its way: the menu does not hold the game then, as the other
 * computer's would wait. */
int openrac_match_room_busy(void);

/* The server for the next room: the one of this run, else the player's own, else the default. NULL
 * in a program without a window, which opens no rooms from a menu. */
const char* openrac_match_room_server(void);

/* The code in a text that the player pasted, "the code is ABC234", or else its letters as far as
 * they can be a code's. Empty in a program without a window. */
void openrac_match_room_code_in(const char* text, char code[OPENRAC_MATCH_ROOM_CODE + 1]);

/* Puts the code of a new room on the clipboard: it is what the player sends next. */
void openrac_match_room_copy(const char* code);

#ifdef __cplusplus
}
#endif

#endif
