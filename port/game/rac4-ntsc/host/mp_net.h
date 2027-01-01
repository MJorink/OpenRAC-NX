/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's online play in the game: one client (mp_client.h), its objects (mp_objects.h) and the
 * game's own calls answered from them. The disc goes online through SCE-RT: DME's room, its object
 * library and Medius' lobby, over the console's sockets. None of it runs here. These files answer
 * the game at the edge of those libraries, as Up Your Arsenal's mp_net.c does:
 *
 * - mp_net.c     the client's life, its events, and the loaded map's sizes for the checks;
 * - mp_dme.c     DME's room: connection, join, messages, clock;
 * - mp_netobj.c  the replicated objects, in the game's memory;
 * - mp_medius.c  the lobby: never started, as the port's own screens have its work.
 *
 * Before rac4_mp_open only the launcher queue is active. Game thread only. */
#ifndef OPENRAC_RAC4_MP_NET_H
#define OPENRAC_RAC4_MP_NET_H

#include "mp_client.h"
#include "mp_objects.h"
#include "openrac/guest.h"
#include "openrac/net_hits.h"

/* The game's network state (0x00172160, online_session_state). */
#define NET_STATE 0x00172160u
#define NET_CONNECTION (NET_STATE + 0x08u)
#define NET_CONSOLE (NET_STATE + 0x10u) /* this console's DME client */
#define NET_TIME (NET_STATE + 0x218u) /* the match's clock, ms */
#define NET_HOST_HEARD (NET_STATE + 0x7F4u)
#define NET_ALONE (NET_STATE + 0x258u)  /* 1: a match with no network */
#define NET_LINK_LOST (NET_STATE + 0x1681u)
/* A pointer to the settings object's data, of the program loaded. */
#define NET_SETTINGS 0x0021DFE8u
/* The same for the match's rules, RULE_BYTES as the host sent them (channel 23). */
#define NET_RULES 0x0021DFF0u

/* What the game calls a connection. */
#define MP_CONNECTION 1

/* ---- For the port's screens ---- */

/* Connects to a game server. Returns 0 when it cannot. */
int rac4_mp_open(const char* address, const char* name, int locals);
/* Leaves the room and closes the link. */
void rac4_mp_close(void);

/* A part of the port that has packets of its own: the menus, the chat. */
struct rac4_mp_part {
    int32_t extensions; /* EXT_ bits it speaks */
    /* As in struct mp_events. Asked in the order the parts came, until one takes the packet. */
    int (*packet)(void* user, int packet, openrac_net_reader body);
    void* user;
};

#define RAC4_MP_PARTS 8

/* The rooms that play the campaign (coop_room.c). */
struct rac4_mp_campaign {
    void (*message)(int client, int channel, const uint8_t* body, size_t size);
    /* A request was refused: a reason of enum openrac_net_error. */
    void (*refused)(int reason);
    /* The room is gone; `kicked` by the host or the server. */
    void (*left)(int kicked);
};

/* `campaign` is not copied. */
void rac4_mp_campaign(const struct rac4_mp_campaign* campaign);

/* Adds a part, for every link opened from then on. Returns 0 when there is no place left. */
int rac4_mp_part(const struct rac4_mp_part* part);
/* Who is asked about a server's rules (struct mp_events). NULL: no server with rules is entered. */
void rac4_mp_rules(int (*rules)(void* user, const char* key, const char* policy), void* user);
/* The client, NULL while online play is closed. */
struct mp_client* rac4_mp_client(void);
/* Why the last link ended: enum openrac_net_error, -1 for a lost link, 0 for none. */
int rac4_mp_ended(void);
/* Reads and sends. Any place that runs each frame may call it. */
void rac4_mp_pump(void);

/* ---- The host's report of a match, for signed results (mp_report.c) ---- */

/* The server asks for one: RESULTS_START, after its opcode. */
void rac4_mp_report_start(openrac_net_reader body);
/* A message of this console's went out. */
void rac4_mp_report_sent(int flags, int to, int channel, const uint8_t* body, size_t size);
/* Each frame. */
void rac4_mp_report_tick(void);

/* ---- The server's check of everybody's rules and weapons (mp_integrity.c) ---- */

/* A link opens: nothing is asked yet. */
void rac4_mp_integrity_reset(void);
void rac4_mp_integrity_receive(openrac_net_reader body);
/* Each frame. */
void rac4_mp_integrity_tick(void);

/* ---- What the others do that the game does not allow (mp_fairplay.c) ---- */

/* The server's number of the match; 0: it wants no observations. */
void rac4_mp_fairplay_start(uint32_t generation);
void rac4_mp_fairplay_tick(void);
/* Another console's player has fired: the shot's kind, item and stamp from its message. */
void rac4_mp_fairplay_shot(int slot, int kind, int item, int32_t stamp);

/* openrac_game_presence while online play is open (mp_presence.c). */
int rac4_mp_presence(char* out, int size);
/* What friends read beside the player's name: "In match: Conquest, Sarathos". */
void rac4_mp_status(char* out, size_t size);

/* ---- Between the four files ---- */

struct mp_client* mp_net_client(void);
struct mp_objects* mp_net_objects(void);
/* The four games' words of a callback, in memory the game can read. */
gaddr mp_net_words(int32_t a, int32_t b, int32_t c);

/* mp_dme.c */
int mp_dme_joined(void);
void mp_dme_reset(void);
void mp_dme_handlers_reset(void);
void mp_dme_member(int client, int leaves);
void mp_dme_host(int client);
/* Delivers a validated message from a room member to its registered game handler. */
void mp_dme_message(int client, int channel, const uint8_t* body, size_t size);

/* The rows past ten of the match state that `session` sends next. */
void mp_dme_wide_match(int32_t session, const uint8_t* body, size_t size);
void mp_dme_finish_scores(void);

/* The hero in a slot, 0 for none, and whether he takes messages. */
gaddr mp_hero(int slot);
int mp_hero_live(int slot);

/* mp_wide_ids.c: what a message of a room past 16 needs besides the game's own bytes. */
void mp_push_whole(uint8_t body[16]);
void mp_event_sender(uint8_t* event, int client);

/* mp_hits.c */
extern const struct openrac_net_hits_game mp_hits_game;

/* mp_netobj.c */
void mp_netobj_reset_types(void);
extern const struct mp_object_host mp_netobj_host;

/* The ticks the disc would keep this pad back in a match (mp_shots.c). The others' consoles count on
 * a movement packet's place being that much behind its buttons. */
int rac4_mp_pad_lead(gaddr pad);

#endif
