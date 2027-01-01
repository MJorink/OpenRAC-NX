/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Who is in the lobby, the room or the match, and what they say: the server's roster, cards, chat,
 * quick chat, private messages, chat rooms and voice audience, published to the window and to the
 * match HUD in openrac_online. One text for every game with online play; a game gives its link and
 * its world in an mp_talk_game. Only the game thread calls these. */
#ifndef OPENRAC_MP_TALK_H
#define OPENRAC_MP_TALK_H

#include <stddef.h>
#include <stdint.h>

#include "openrac/game_host.h"
#include "openrac/net_frame.h"

enum {
    MP_TALK_LOBBY,
    MP_TALK_PARTY,
    MP_TALK_TEAM,
    MP_TALK_WHISPER
};

/* Where this console stands, asked anew each time it matters. */
typedef struct {
    int ready;       /* the link is up and logged in */
    int extended;    /* the server speaks CHAT2, ROSTER and the rest */
    int rooms;       /* it has named chat rooms and private messages */
    int32_t session; /* this console's */
    int in_room, started, loading;
    int32_t host; /* the room's */
    int menu;     /* the program with the online menus is loaded */
    int map;      /* a match's map is loaded */
    int placed;   /* every player of the match has a character */
    int locals;   /* the players of this console */
    int quick;    /* the set of quick phrases: enum mp_quick_mode */
} mp_talk_state;

/* A member as a server without ROSTER tells it. */
typedef struct {
    int32_t session;
    int client;
    const char* name;
} mp_talk_member;

/* What the talk asks of a game. Those marked "may be NULL" have a plain answer without one. */
typedef struct {
    int teams;           /* how many the game has */
    const char* version; /* on the player's card when the window names none */
    const char* target;  /* the system on it, for one that has no number */
    int official;        /* a build of the project's own */
    void (*state)(mp_talk_state* out);
    int64_t (*now)(void); /* a steady clock in milliseconds */
    /* Sends a packet to the game server: all that follows its number. */
    void (*send)(int packet, const uint8_t* body, size_t size);
    /* A line for the net log, only called while that is on. */
    int (*logging)(void);
    void (*log)(const char* event, int32_t session, int value);
    /* The game's own number for a session; may be NULL. */
    int32_t (*game_id)(int32_t session);
    /* Member `index` of the room from a server without ROSTER; 0 past the last. May be NULL. */
    int (*member)(int index, mp_talk_member* out);

    /* The player's own blocks: by account and by the server's directory. May be NULL. */
    int (*blocked)(int32_t session, uint64_t account);
    int (*silenced)(int32_t session);
    /* The evidence a report can carry: a line came that was kept (0, 0: dropped); a line of a
     * chat room that is in the history already. May be NULL. */
    void (*delivered)(int32_t sender, int32_t message);
    int (*replayed)(int32_t sender, int32_t message);

    void (*named)(int32_t session, const char* name); /* a roster names a player; may be NULL */
    void (*settled)(void);                            /* the lobby's roster came; may be NULL */
    /* A line was put in the history; may be NULL. */
    void (*said)(const struct openrac_chat_member* player, int channel, const char* text);
    void (*frame)(void); /* once per tick; may be NULL */
    /* This player's card for friends to see, -1 and "" for a hidden one; may be NULL. */
    void (*activity)(int platform, int input, const char* label);

    /* The place of the ear and its axes, and of the character in a slot. 0: none now. */
    int (*ear)(struct openrac_voice_scene* view);
    int (*character)(int slot, float position[3]);
} mp_talk_game;

/* Gives the talk its game. The struct must last. */
void mp_talk_use(const mp_talk_game* game);

/* The link is logged in: publishes the player's own calls (send, mute). */
void mp_talk_open(void);
/* Each frame, on every screen. */
void mp_talk_tick(void);
/* Takes ROSTER, CARD, CHAT, CHAT2, WHISPER, VOICE_ROSTER and ROOMS (its first four operations).
 * CHAT is the only one for a server that does not speak the others. */
void mp_talk_receive(int packet, openrac_net_reader body);
/* Takes PARTY_RULES: the devices the room takes. One it does not take stays off the player's card
 * and out of the match, and still works the port's own menus and the chat. */
void mp_talk_rules(openrac_net_reader body);
/* The link is gone. The history stays for the next one. */
void mp_talk_close(void);
/* The player signed out: nothing of the session stays. */
void mp_talk_logout(void);

/* Says a line: channel 1 to the team only, `quick` 0 to 7 in the wheel's order or -1 for `text`.
 * Returns whether it went out. */
int mp_talk_send(int team, int quick, const char* text);

/* Start queued lines once for both local views. Return zero while the feed is covered. */
int mp_talk_present(int64_t now);
/* Discard pending display times when leaving the match, keeping scrollback intact. */
void mp_talk_end_feed(void);

/* Adds a line of the port's own to the history: a player's name and what they did, in English, or
 * with no player a whole sentence. Shown while chat is on. */
void mp_talk_event(const struct openrac_chat_member* player, const char* english);

/* ---- The chat rooms of a server and private messages, for the menus ---- */

/* Room indices are stable on one connection. Each room takes 64 players. */
typedef struct {
    char name[49];
    int players;
} mp_room_row;

/* The last accepted room list, including any count updates. */
typedef struct {
    int count, selected;
    mp_room_row rows[32];
    const char* notice;
} mp_room_list;

/* Count zero means the server has no named rooms or the list is still loading. */
const mp_room_list* mp_rooms(void);
/* Ask to switch. The selected index only changes on server confirmation. */
int mp_room_join(int index);
/* The current roster includes public cards, account ids, mutes and speaking state. */
const struct openrac_chat_member* mp_room_players(int* count);
/* Return the current room's lines, including local joins and leaves, oldest first. */
const struct openrac_chat_line* mp_room_lines(int* count);
/* Hold to transmit flat lobby audio. Release on blur or when closing the screen. */
void mp_room_talk(int held);
/* Send private text to another session, including players outside the roster. */
int mp_whisper(int32_t session, const char* text);
/* Channel 3 is private. Each line carries both the sender and destination. */
const struct openrac_chat_line* mp_whispers(int* count);

#endif
