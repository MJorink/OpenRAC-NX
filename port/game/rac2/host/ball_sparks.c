/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * The sparks of the Thermanator's ball. Where the ball hits (func_L00_003E0240 and its two copies), it
 * throws eight of them, each with a velocity of four words of which it sets three. The fourth is the
 * spark's own gravity, 0 for the usual one (func_002BE400), and the game reads what its stack held
 * there. The port's stack holds something else: a large number, which threw the sparks out of sight
 * on their second tick. It is 0 here, as the sparks fall in PCSX2.
 */
#include "game_protos.h"
#include "rac2.h"

/* The gravity word after `previous` in the callers' frame: the last of the velocity (seen in game
 * code: 0x003281F0 has `previous` at the frame's start and the velocity right after it). */
#define VELOCITY_GRAVITY 0x1Cu

int func_003286D0__game(gaddr ball, gaddr previous);

/* Whether the ball hit something on its way from `previous`, a local of its update, which makes the
 * sparks right after a hit. */
int func_003286D0(gaddr ball, gaddr previous) {
    const int hit = func_003286D0__game(ball, previous);

    GREF(float, previous + VELOCITY_GRAVITY) = 0.0f;

    return hit;
}
