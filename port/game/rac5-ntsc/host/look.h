/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a player's devices do to the camera beside the pad's report: the mouse and the gyro turn
 * it by an angle, and the right stick's sensitivity above 100 % makes it faster. The game's
 * cameras take it here and nowhere else (camera_look.c), so that whoever plays both players from
 * somewhere else can answer for them. Whole numbers, for the same turn on every computer. */
#ifndef OPENRAC_RAC5_LOOK_H
#define OPENRAC_RAC5_LOOK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The speed of the stick as it is: speeds are in hundredths of it. */
#define RAC5_LOOK_SPEED 100

typedef struct rac5_look {
    uint16_t speed; /* how fast a full push of the right stick turns: RAC5_LOOK_SPEED */
    int16_t left;   /* the turn to the left since the last call, in 65536ths of a whole turn */
    int16_t down;   /* the tilt downwards, the same way */
} rac5_look;

/* Says what player `player` (0 or 1) does to his camera in this frame of the game, and takes it:
 * the next call starts from nothing. Called once a frame for each player whose camera turns. */
typedef void (*rac5_look_fn)(int player, rac5_look* look);

/* The keyboard and mouse's answer for the first player (game/rac5/keyboard_mouse); NULL takes it
 * away. */
void rac5_look_set_source(rac5_look_fn source);

/* Another answer for both players in place of the devices here; NULL for the devices. */
void rac5_look_set_override(rac5_look_fn override);

/* What the devices here do now: the answer without an override. */
void rac5_look_of_devices(int player, rac5_look* look);

/* Whether player `player` sees through his own eyes now, to look around or to aim. */
int rac5_looks_around(int player);

/* How many of these frames the game shows in a second: another number for each release. */
int rac5_steps_a_second(void);

#ifdef __cplusplus
}
#endif

#endif
