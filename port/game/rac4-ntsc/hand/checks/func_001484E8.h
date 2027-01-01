// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* rac3-pal/mp's voice.h, its part for this routine: peaks in order, the last past every bin. */
static void seed_(uint32_t* a) {
    const uint32_t peaks = 0x01810000u, energy = 0x01820000u, table = 0x01830000u;
    uint32_t bin = 0;
    for (uint32_t i = 0; i < 300; ++i) {
        bin += 1 + rnd(rnd(2) ? 3 : 20);
        W32(peaks + 4 * i, i < 299 ? bin : 100000);
        WF(energy + 4 * i, rndf(0, 100));
        WF(table + 4 * i, rndf(0, 1));
    }
    a[0] = fbits(rndf(10, 80));
    a[1] = peaks;
    a[2] = rnd(300);
    a[3] = energy;
    a[4] = rnd(8) ? 20 + rnd(110) : rnd(4);
    a[5] = fbits(rndf(0, 2));
    W32(0x0016F860, table);
}

#define SEED(a) seed_(a)
