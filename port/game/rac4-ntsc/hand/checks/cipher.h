// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_01EAE4F0: the cipher's state, data apart from it, 1 to 100 bytes. */
#define SEED(a) (a[0] = 0x01810000u + 16 * rnd(64), a[1] = 0x01820000u + rnd(64), a[2] = 1 + rnd(100))
