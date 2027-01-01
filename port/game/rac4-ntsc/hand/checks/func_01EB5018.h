// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A connection of each kind, with calls that succeed most times. */
static bool refused_;  // no port is ever free

static void seed_(uint32_t* a) {
    const uint32_t options = 0x01813000u;

    refused_ = rnd(6) == 0;
    a[0] = 0x01810000u;
    a[1] = rnd(6) ? rnd(0x7FFFFFFF) : 0;
    a[2] = 0x01811000u;
    a[3] = options;
    a[4] = 0x01812000u;
    W32(a[2], rnd(4) ? rnd(65536) : 0);
    W32(options, rnd(10) ? rnd(4) : 4 + rnd(100));
    W32(options + 4, rnd(5) ? rnd(100) : 0);
    W32(options + 8, rnd(3));
    W32(options + 12, rnd(100));
    W32(0x001694FC, rnd(12) ? 1 : 0);
}

static uint32_t returned_(uint32_t at) {
    switch (at) {
        case 0x01EA9BC8:
            return static_cast<uint32_t>(next64());
        case 0x01E9C4A0:
            return refused_ || rnd(3) == 0;
        case 0x01E9C620:
            return rnd(3) ? 0 : rnd(2) ? 0u - 500 : 7;
        case 0x01E9D2A0:
            return rnd(4) ? 0 : 0u - 1;
        default:
            return 0;
    }
}

#define SEED(a) seed_(a)
#define RETURNS(at, n, kind) returned_(at)
