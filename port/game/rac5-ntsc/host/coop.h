/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The game for two players, each at a computer of his own (coop.c). Both computers run the same
 * match from the same two pads, as one console does; what travels is the pads. Game threads
 * only. */
#ifndef OPENRAC_RAC5_COOP_H
#define OPENRAC_RAC5_COOP_H

#include <stdint.h>

#include "game/common/lib/pad_report.h"
#include "openrac/match_room.h"

/* Such a game is being played: its pads are the ones both computers share. */
int rac5_coop_on(void);

/* How the way to a match stands (coop_room.c). */
enum rac5_coop_phase {
    RAC5_COOP_OFF,
    RAC5_COOP_MEETING,  /* the link is there: this program says who it is until the other has */
    RAC5_COOP_STARTING, /* the port goes through the front end */
    RAC5_COOP_PLAYING,
    RAC5_COOP_ALONE /* the other player is gone */
};
enum rac5_coop_phase rac5_coop_phase(void);

struct coop_link;

/* Meets the other player over `link`, from the main menu on; `own` is 0 for the one whose memory
 * counts. The match begins by itself once both programs know each other. */
void rac5_coop_meet(const struct coop_link* link, int own);

/* Ends it: this player goes on alone in a match, and is back in his own game before one. `why` is
 * for the player, NULL when there is nothing to tell, and `reason` what it is about. */
void rac5_coop_leave(enum openrac_match_room_reason reason, const char* why);

/* Why the last game for two ended, "" when it came to its end. */
const char* rac5_coop_ended(void);
enum openrac_match_room_reason rac5_coop_ended_by(void);

/* The delay of this player's buttons, in milliseconds. */
int rac5_coop_delay_ms(void);

/* The player who sits here: 0 or 1. */
int rac5_coop_own(void);

/* The game reads its pads next (pad.c). Once a vertical blank this is the game's tick: it waits
 * here until the other player's pad is there. */
void rac5_coop_pads_read(void);

/* A vertical blank of the game (threads.c). */
void rac5_coop_blank(void);

/* What player `port` holds for this tick, as openrac_pad_report gives it. Always 1: both have a
 * pad. */
int rac5_coop_report(int port, uint8_t report[OPENRAC_PAD_REPORT]);

/* The controller here that shakes for player `port`, -1 for none. */
int rac5_coop_motor(int port);

/* From the start (threads.c), before the game's own: links the players when one is asked for, and
 * lets the port's menu do so later (coop_room.c). */
void rac5_coop_install(void);
void rac5_coop_room_install(void);

#endif
