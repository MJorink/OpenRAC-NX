/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The campaign's co-op levels with three and four heroes. The disc plays them with two; with two, and in
 * every other level, the game runs as it does on the disc. All of it goes by the game's memory alone, so
 * that several computers can run the same level in step (coop.h). Game thread only. */
#ifndef OPENRAC_RAC4_COOP_HEROES_H
#define OPENRAC_RAC4_COOP_HEROES_H

#include "openrac/guest.h"

/* The most heroes: a local match's. */
#define COOP_HEROES_MOST 4

/* How many heroes a co-op level that starts from now on is played with, 2 to 4; 0 for the player's
 * setting (`game_coop_heroes`, or OPENRAC_RAC4_COOP_HEROES). */
void rac4_coop_want(int heroes);

/* The heroes of the level: 2 to 4 in a co-op level, 1 in any other of the campaign, 0 in a match. */
int rac4_coop_heroes(void);

/* Whether they are more than the disc has. */
int rac4_coop_wide(void);

/* Hero `slot` of this console, a guest address, and whether he is up: he has health and is not waiting
 * to come back. */
gaddr rac4_coop_hero(int slot);
int rac4_coop_up(gaddr hero);

/* The game's pad record of `slot`: the first, and the three of the second port. */
gaddr rac4_coop_pad_record(int slot);

/* Addressless imports of the game's code (libraries.tsv): whose controls a page of the pause menu shows. */
int game_coop_page_hero(int page);
/* The same, for the levels' own rules (coop_rules.c). */
int game_coop_extra_up(void);
int game_coop_slot_of(gaddr moby);
int game_coop_slot_in(int mask, int bit);
int game_coop_hunted(void);
int game_coop_nearest(gaddr moby);
int game_coop_boss(gaddr vars);

/* While it holds, the game's list of ten heroes has only some of them, for a function of the game that
 * asks each of the list about two. */
struct coop_roster {
    gaddr kept[COOP_HEROES_MOST];
};

void rac4_coop_roster_take(struct coop_roster* kept);
void rac4_coop_roster_set(int place, gaddr hero);
void rac4_coop_roster_give(const struct coop_roster* kept);

#endif
