// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_0012E320: timer 2 with and without a flagged overflow, any divider. */
#define SEED(a)                                                                                    \
    (W32(0x10001000, rnd(0x10000)),                                                                \
     W32(0x10001010, (rnd(2) ? 0x800 : 0) | rnd(4)),                                               \
     W32(0x165D28, rnd(100000)))
