// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* The surface word of the last collision, negative in one trial of three. */
#define SEED(a) W32(0x0023975Cu, rnd(3) ? rnd(0x7FFFFFFF) : 0x80000000u | rnd(256))
