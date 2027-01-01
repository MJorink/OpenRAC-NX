/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The game's memory in numbers, at every vertical blank, to find where two runs of the same
 * script part (state_sums.c). For tests only. */
#ifndef OPENRAC_RAC5_STATE_SUMS_H
#define OPENRAC_RAC5_STATE_SUMS_H

#include <stdint.h>

/* Writes what the test asked for at vertical blank `field`; nothing without a test. From the
 * scheduler, before the game's own handlers of the blank. */
void rac5_state_sums(uint64_t field);

#endif
