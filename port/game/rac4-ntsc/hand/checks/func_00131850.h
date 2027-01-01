// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Most numbers around the ones an unsigned int holds: exponents from a half to 2^36, two in three positive. */
#define SEED(a) (a[0] = rnd(4) ? (rnd(3) ? 0 : 0x80000000u) | (126 + rnd(38)) << 23 | (rnd(1 << 23)) : a[0])
