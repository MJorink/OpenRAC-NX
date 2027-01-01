// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* An object in the states that turn it by its target or its part, and in others; its part's place is a function's. */
static uint32_t part_;

static void vector_(uint32_t at) {
    for (uint32_t i = 0; i < 16; i += 4) {
        WF(at + i, rndf(-100, 100));
    }
}

static void seed_(uint32_t* a) {
    const uint32_t vars = kArena + 0x20000, target = kArena + 0x21000, driver = kArena + 0x22000;
    part_ = kArena + 0x23000;
    a[1] = kArena + 0x24000;
    W8(a[1] + 0x20, rnd(4) ? 8 + rnd(2) : rnd(12));
    W8(a[1] + 0x69, rnd(6) ? 3 : rnd(6));
    W32(a[1] + 0xAC, vars);
    W32(vars + 0x1D8, rnd(8));
    W32(vars + 0x1FC, rnd(2) ? target : 0);
    W32(vars + 0x204, driver);
    W32(driver + 0x3C, 0x0052F0C8);
    vector_(target + 0x10);
    vector_(part_);
}

#define SEED(a) seed_(a)
#define RETURNS(at, n, r) ((r) == 'f' ? fbits(rndf(-3, 3)) : (at) == 0x5A16E8 ? part_ : fbits(rndf(-50, 50)))
