/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a game that two computers play in step (openrac/coop_step.h) needs of the program
 * (program/in_step.cpp): what the game hears of its sounds must come at the same tick on both,
 * and a wait for the other player must leave no trace in the game. Game thread. */
#ifndef OPENRAC_IN_STEP_H
#define OPENRAC_IN_STEP_H

#ifdef __cplusplus
extern "C" {
#endif

/* From here on, until the end, the sounds and streams move on by one vertical blank's samples at
 * each openrac_in_step_sound, and the device plays them from a queue, some 40 ms later. Streams
 * are read as they start. Otherwise they move at the device's pace, so that what the game asks
 * about them has another answer in every run. */
void openrac_in_step_begin(void);
void openrac_in_step_end(void);

/* One vertical blank of the game went by: its samples. */
void openrac_in_step_sound(void);

/* A blank in which the game waits for another player: the window shows the last picture and
 * answers its events. For the game it did not happen. */
void openrac_in_step_wait(void);

#ifdef __cplusplus
}
#endif

#endif
