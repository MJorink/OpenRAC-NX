/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A stand-in for hostgen's game_protos.h, for unit tests that compile a piece of Size Matters' host C
 * (port/game/rac5-ntsc/host) without a disc: only what those pieces call, each defined by the test. */
#ifndef OPENRAC_GAME_PROTOS_H
#define OPENRAC_GAME_PROTOS_H
#include "openrac/guest.h"

/* rad.c: the scheduler's clock, a field's wait, and the game's own file calls. */
unsigned long long game_GetTimerSystemTime(void);
int game_sceGsSyncV(int a0);
int game_ps2fioOpen(gaddr a0, int a1, unsigned short a2);
long long game_ps2fioLseek(int a0, long long a1, int a2);
int game_ps2fioRead(int a0, gaddr a1, int a2);
int game_ps2fioClose(int a0);

#endif
