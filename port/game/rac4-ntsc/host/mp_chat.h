/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a player of Deadlocked sees and hears of the others during an online match, on the code every
 * game shares (common/lib/mp_talk.h, mp_pings.h, mp_match_hud.h):
 *
 * - mp_chat.c      chat, roster and voices: the link, the room and the places of the voices;
 * - mp_ping.c      the marks for the team: the camera, the ray and the pictures;
 * - mp_hud.c       the view's measures, the game's boxes, its own lines, names and scores;
 * - mp_spectate.c  whom a player who is out of the match watches.
 *
 * Game thread only. */
#ifndef OPENRAC_RAC4_MP_CHAT_H
#define OPENRAC_RAC4_MP_CHAT_H

#include <stddef.h>
#include <stdint.h>

#include "../../common/lib/mp_match_hud.h"
#include "openrac/guest.h"
#include "openrac/net_frame.h"

#define MP_CHAT_TEAMS 10 /* the teams the disc has */

/* ---- mp_chat.c ---- */

/* The link was opened, each frame of it, and its end. */
void rac4_talk_open(void);
void rac4_talk_tick(void);
void rac4_talk_close(void);

/* The map of a match is loaded, a split-screen one too. */
int rac4_match_map(void);
/* The room's match has begun: its map loads or is up. */
int rac4_match_started(void);
/* A slot's hero, 0 for none. */
gaddr rac4_match_hero(int slot);
/* Squared distance from the eye of the view being drawn to a hero. */
float rac4_match_distance_squared(gaddr hero);
/* The hero of this console's player `local`, 0 for none. */
gaddr rac4_local_hero(int local);
/* A field of the match's settings, 0 while there are none. */
gaddr rac4_match_settings(void);

/* ---- mp_ping.c ---- */

void rac4_ping_use(void);
/* Draws player `local`'s marks and puts the one he let go of; after the view's reticles. */
void rac4_ping_view(int local, const MpHud* hud);

/* ---- mp_hud.c ---- */

/* The drawing calls of the program that is loaded. */
extern const MpHud rac4_hud_calls;

/* Each frame: which players' directional pads are free for the port, and the link's own message. */
void rac4_match_hud_tick(void);
/* A text of the port's in the game's bytes, in memory that lasts until the next call. */
gaddr rac4_match_text(const char* utf8);
/* The game's message box at the bottom of the picture, for `frames`. */
void rac4_match_message(gaddr text, int frames);
/* 1 while the composer covers this player's view: the game's interface is not drawn. */
int rac4_match_hud_covered(int local);

/* ---- mp_spectate.c ---- */

/* The slot of the hero whose view player `local` has: his own, or another's when he is out. */
int rac4_watched(int local);
/* The player takes no more part in this match. */
int rac4_out_of_match(gaddr hero);
/* Each frame: who is watched, by the buttons, and the box that says so. */
void rac4_spectate_tick(void);

#endif
