// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A flyer that leans, climbs and steers either way or not at all. */
static void flyer(uint32_t* a) {
    const uint32_t moby = 0x01500000, vars = 0x01510000, body = 0x01520000;
    a[0] = moby;
    W8(moby + 0x20, rnd(6) ? 4 : rnd(6));
    W32(moby + 0xAC, vars);
    W32(vars + 0x170, body);
    for (int i = 0; i < 4; ++i) {
        WF(moby + 0xC0 + 4 * i, rndf(-1, 1));
        WF(body + 0x250 + 4 * i, rndf(-1, 1));
    }
    for (int i = 0; i < 3; ++i) {
        WF(vars + 0x1DC + 4 * i, rndf(-1, 1.5f));
    }
    WF(vars + 0x1F0, rnd(4) ? rndf(-1, 1) : 0);
    WF(vars + 0x1F4, rnd(4) ? rndf(-1, 1) : 0);
    for (int i = 0; i < 9 * 0x40; i += 4) {
        WF(vars + 0x3F0 + i, rndf(-9, 9));
    }
}

#define SEED(a) flyer(a)
