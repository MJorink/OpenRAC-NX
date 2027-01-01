/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' follow camera nearer or farther, by the player's Camera distance.
 *
 * The camera stands so far behind what it follows and so high above it, the two of them each a
 * value that eases towards a target (seen in game code: LEVEL_01 0x0045E8). The game sets the
 * targets: 8 and 1.139 for most of a level (seen in memory), other ones for some places and moves.
 * All that the camera does at a wall, on a slope or in a jump follows from the two values, so the
 * targets are the player's while the game steps towards them, and the game's own again after. The
 * height counts from the point the camera looks at, which keeps the angle it looks down by. */
#include "coop.h"
#include "draw.h"
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The originals (libraries.tsv). */
void func_L01_00D4DA68__game(void);
void func_L01_00D4F968__game(void);

/* The follow camera that steps now: one for each player. */
#define CAMERAS RAC5_LEVEL_DATA(0x0022BB80u)
#define CAMERA_BYTES 0x1CC0u
#define CAMERA_NOW RAC5_LEVEL_DATA(0x001EF254u)
/* Its two tracks: how far behind, and how high. */
#define CAMERA_RADIUS 0x78u
#define CAMERA_HEIGHT 0x8Cu
/* A track: its value, how fast that moves, and where to. */
#define TRACK_RATE 0x4u
#define TRACK_TARGET 0x8u
/* How high above what the camera follows it looks. */
#define LOOK_HEIGHT 0.3f

/* How many times the game's own distance each player's camera stood at in its last step. */
static float last_times[2] = {1.0f, 1.0f};

/* Returns `own`, a length of the game's, `times` as long; it counts from `from`. */
static float scaled(float own, float from, float times) {
    return from + (own - from) * times;
}

/* A track that rests has no speed to follow the player's slider with. */
static void rest_at_target(gaddr track) {
    /* One that moves gets there by itself. */
    if (GREF(float, track + TRACK_RATE) == 0.0f) {
        GREF(float, track) = GREF(float, track + TRACK_TARGET);
    }
}

/* Runs `step`, one of the game's that moves the two values to their targets, with the targets where
 * the player wants the camera. */
static void step_at_distance(void (*step)(void)) {
    const gaddr camera = GREF(gaddr, CAMERA_NOW);
    const int player = ((camera - CAMERAS) / CAMERA_BYTES) & 1;
    /* Two computers in one game compute the same numbers. */
    const float times = rac5_coop_on() ? 1.0f : openrac_game_camera_distance();
    const int moved = times != last_times[player];

    last_times[player] = times;

    /* The game's own distance. */
    if (times == 1.0f && !moved) {
        step();
        return;
    }

    const gaddr radius = camera + CAMERA_RADIUS;
    const gaddr height = camera + CAMERA_HEIGHT;
    const float own_radius = GREF(float, radius + TRACK_TARGET);
    const float own_height = GREF(float, height + TRACK_TARGET);

    GREF(float, radius + TRACK_TARGET) = scaled(own_radius, 0.0f, times);
    GREF(float, height + TRACK_TARGET) = scaled(own_height, LOOK_HEIGHT, times);

    /* The slider moved since the last step. */
    if (moved) {
        rest_at_target(radius);
        rest_at_target(height);
    }

    step();
    GREF(float, radius + TRACK_TARGET) = own_radius;
    GREF(float, height + TRACK_TARGET) = own_height;
}

/* rac5ResetCamera, LEVEL_01 + 0x0026E8: the follow camera goes behind the hero at once. */
void func_L01_00D4DA68(void) {
    step_at_distance(func_L01_00D4DA68__game);
}

/* rac5StepCamera, LEVEL_01 + 0x0045E8: its distance, height and angles, once a frame. */
void func_L01_00D4F968(void) {
    step_at_distance(func_L01_00D4F968__game);
}
