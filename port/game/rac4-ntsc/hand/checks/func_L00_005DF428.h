// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A moby of a lighting volume, in and out of its cube; the volume test it calls says no most times. */
static void seed_(uint32_t* a) {
    const uint32_t lights = 0x01810000u, index = rnd(4);

    a[0] = 0x01820000u;
    W32(0x00222390, rnd(8) ? lights : 0);
    W8(a[0] + 0x3B, index);
    for (uint32_t i = 0; i < 4; i++) {
        WF(a[0] + 0x10 + 4 * i, rndf(-2, 2));
        W16(lights + 2 * i, 0x40 + 0x90 * i);
    }
    for (uint32_t i = 0; i < 16; i++) {
        WF(lights + 0x40 + 0x90 * index + 4 * i, rndf(-0.4f, 0.4f));
    }
}

#define SEED(a) seed_(a)
#define RETURNS(at, n, kind) (rnd(4) == 0)
