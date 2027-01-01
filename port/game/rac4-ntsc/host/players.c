/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Who shares the screen, as Up Your Arsenal says it (rac3-pal/host/mp_maps.c): told each frame, so
 * that every player keeps what they play with (openrac_game_local_players) and the keyboard can be a
 * second player's. Deadlocked has two in the campaign, two on one console online, and up to four in a
 * local game (LOCAL PLAY), where a player joins from any controller with Square. */
#include <stddef.h>
#include <stdint.h>

#include "coop.h"
#include "mp_front.h"
#include "mp_front_live.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"

/* The pointer to how many heroes this console plays. */
#define LOCAL_PLAYERS 0x0021DDA4u
/* The most of them: the local game's players. */
#define LOCAL_MOST 4

/* Frames the local game's wish lasts: its pages ask once a frame, and the step from one to the next
 * takes a few. */
#define WANT_FRAMES 60

static int s_want_frames;

/* The frame hook another part set before this one, which runs first. */
static void (*s_previous)(unsigned frame);

void func_L00_00747638__game(gaddr page);
void rac4_players_install(void);

/* 0x00747638 of the menus: the local game's page of players gives an empty place to a controller that
 * asks for one. */
void func_L00_00747638(gaddr page) {
    s_want_frames = WANT_FRAMES;
    func_L00_00747638__game(page);
}

/* How many heroes the game says this console plays; 1 when it has not said yet. */
static int playing(void) {
    /* Online the others sit at their own computers. */
    if (rac4_coop_on()) {
        return 1;
    }

    const gaddr count = GREF(gaddr, LOCAL_PLAYERS);

    if (count == 0 || count > GUEST_RAM_SIZE - 4u || (count & 3u) != 0) {
        return 1;
    }

    const int32_t players = GREF(int32_t, count);

    return players > 1 && players <= LOCAL_MOST ? players : 1;
}

static void on_frame(unsigned frame) {
    if (s_previous != NULL) {
        s_previous(frame);
    }

    int players = playing();

    /* A second player of this console joins the online screens before the game counts him. */
    if (players < 2 && rac4_front_is_open() && rac4_front_seats() > 1) {
        players = 2;
    }

    if (s_want_frames > 0) {
        s_want_frames--;
        players = LOCAL_MOST;
    }

    openrac_game_local_players(players);
}

/* From the startup (entry.c). */
void rac4_players_install(void) {
    s_previous = openrac_game_on_frame;
    openrac_game_on_frame = on_frame;
}
