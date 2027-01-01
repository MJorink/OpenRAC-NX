/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The campaign with two to four players, each at a computer of his own. Every computer runs the same
 * level with all the players from the same pads (coop_step.h), as one console does with its two; what
 * travels is the pads. At the start of a level, and for a player who comes back, the host's copy of the
 * game's memory goes to the others (coop_state.h). Game thread only. */
#ifndef OPENRAC_RAC4_COOP_H
#define OPENRAC_RAC4_COOP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A campaign online is being played: its pads are the ones all computers share. */
int rac4_coop_on(void);
/* The players who have a hero, and which of them sits here. */
int rac4_coop_seats(void);
int rac4_coop_own(void);

/* The game reads its eight pads next (pad.c). Here the game waits for the others. */
void rac4_coop_pads_read(void);
/* What controller `pad` holds for this tick; 0 for a place without a player. */
int rac4_coop_pad(int pad, uint16_t* buttons, uint8_t analog[4]);
/* The controller here that shakes for `pad`'s player, -1 for none. */
int rac4_coop_motor(int pad);
/* The camera's speed for the right stick of player `player` (camera_latch.c). */
float rac4_coop_camera_speed(int player);
/* The look `seat` chose in the staging room, the campaign's number of it, 0 for none; -1 when the campaign is
 * not online. Only for drawing. The game's memory holds the first two seats' alone. */
int rac4_coop_skin(int seat);

/* What the room agreed on (the co-op pages, mp_front_coop.c). */
struct rac4_coop_plan {
    int level, mission; /* 21 to 35, and the place in the level's list, -1 for none */
    int difficulty;
    int slot; /* the host's saved game that is played on, -1 for a new one; the guests' own are not read */
    unsigned seats; /* a bit for each player, seat 0 first */
    int own, host;  /* seats */
    int look[4]; /* each seat's, as the room had them at the start (the campaign's numbers) */
};

/* Why a campaign online is over. */
enum rac4_coop_end {
    RAC4_COOP_GOES_ON,
    RAC4_COOP_LEFT_BY_CHOICE, /* this player left */
    RAC4_COOP_LINK_LOST,      /* and could not be brought back */
    RAC4_COOP_NOT_ALIKE,      /* the games could not be brought to the same place */
    RAC4_COOP_CARD_FAILED     /* the guest could not apply the host's card */
};

/* Starts the plan, from the multiplayer menus' program: the game goes to the level, everyone meets there.
 * Returns 0, with nothing started, for a plan that cannot be played or without a link to the room. */
int rac4_coop_start(const struct rac4_coop_plan* plan);
/* This player leaves; the others play on. The game goes back to the menus. */
void rac4_coop_leave(void);
/* How the last campaign ended, once; RAC4_COOP_GOES_ON while one runs or none did. */
int rac4_coop_take_end(void);

/* Apply the host's meeting message to a guest, with only its temporary card as a destination.
 * Publishes the tick only on RAC4_COOP_GOES_ON. Otherwise the guest must leave for the reason returned. */
enum rac4_coop_end rac4_coop_restore(
    const uint8_t* copy, uint32_t size, const char* card_dir, uint32_t* tick
);

/* The time since the campaign's last meeting by its ticks, in milliseconds and never 0 (clock.c). */
uint32_t rac4_coop_ms(void);

/* From the startup (entry.c). */
void rac4_coop_install(void);

#ifdef __cplusplus
}
#endif

#endif
