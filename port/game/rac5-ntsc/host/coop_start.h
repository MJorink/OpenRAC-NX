/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * How a game for two players at two computers begins (coop.c): what the two programs agree on
 * before the game's first step, and the way through the front end, which the port goes by
 * itself in both. */
#ifndef OPENRAC_RAC5_COOP_START_H
#define OPENRAC_RAC5_COOP_START_H

#include <stdint.h>
#include <time.h>

#include "openrac/coop_step.h"

/* What one program tells the other about itself. Whole words only: it travels as it is. */
struct rac5_coop_hello {
    uint32_t protocol; /* RAC5_COOP_PROTOCOL */
    uint32_t build;    /* the program's: two builds do not play together */
    uint32_t memory;   /* the game's memory before its first step: the disc's */
    int32_t language;  /* the host's counts */
    int32_t date[6];   /* the host's: second, minute, hour, day, month from 0, year from 1900 */
};

#define RAC5_COOP_PROTOCOL 1u

/* Before the game's first step: keeps the sum of its memory, which says which disc it is. */
void rac5_coop_note_disc(void);

/* What this program says, from here on to another player. The host's language and date are the ones
 * both use. */
struct rac5_coop_hello rac5_coop_hello_here(int host);

/* The game for two is over: this program's language again. */
void rac5_coop_forget_hello(void);

/* Takes the other's, sizeof(struct rac5_coop_hello) bytes. */
void rac5_coop_take_hello(const uint8_t* bytes);

/* 1 once the other's hello is here and fits, -1 when it does not, 0 before; and why it does
 * not. */
int rac5_coop_met(void);
const char* rac5_coop_why(void);

/* This program's build, for the server's log. */
const char* rac5_coop_build(void);

/* The date both games read. */
struct tm rac5_coop_date(void);

/* Whether the menu before the levels for two players is loaded: the front end is over. */
int rac5_coop_menu_is_there(void);

/* Whether the front end runs, and whether it shows its main menu, where the way to a match
 * begins, or the films that it plays when nobody presses anything there. */
int rac5_coop_in_front_end(void);
int rac5_coop_at_title(void);

/* Whether the main menu is up with its item for two players selected. */
int rac5_coop_two_players_selected(void);

/* What the port presses in the front end, to get there. */
struct coop_pad rac5_coop_pilot(void);

#endif
