/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The threads of Size Matters (threads.c). */
#ifndef OPENRAC_RAC5_THREADS_H
#define OPENRAC_RAC5_THREADS_H

#include <stdint.h>

/* Runs `start` as the game's main thread, and the threads it makes beside it, until the main thread
 * ends. Returns what `start` returns. */
int rac5_threads_run(int (*start)(void));

/* The scheduler's clock, in microseconds since the start. */
uint64_t rac5_threads_clock(void);

/* The calls of GetTimerSystemTime so far, each a microsecond of the time it gives (kernel.c). */
extern uint64_t rac5_time_calls;

/* The vertical blanks since the start. */
uint64_t rac5_threads_fields(void);

/* Calls `work` on the scheduler's own stack, where the window may draw, and goes on: the game's
 * clock stands still meanwhile, and no other thread runs. From a thread of the game. */
void rac5_threads_outside(void (*work)(void));

/* The clock, the threads' states and the semaphores as plain numbers, for a program that plays the
 * same game in step (coop.c). The copy is made anew by each call and stays at one place. */
void* rac5_threads_copy(uint32_t* size);

/* Takes what was written over that copy. Returns 0, with nothing changed, when the threads here do
 * not wait at the places that the copy's do. */
int rac5_threads_take_copy(void);

/* A checksum of the clock, the threads' states and the semaphores (state_sums.c). */
uint32_t rac5_threads_sum(void);

#endif
