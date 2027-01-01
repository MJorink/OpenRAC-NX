// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A place in main memory, up to 32 quadwords, an offset into the scratchpad. */
#define SEED(a) (a[0] = arena(), a[1] = rnd(33), a[2] = 16 * rnd(0x380))
