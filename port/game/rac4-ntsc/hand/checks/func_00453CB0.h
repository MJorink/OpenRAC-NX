// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* rac3-pal's func_0038E000.h with this game's view: upright, with spheres in front of it. */
static void seed_(uint32_t* a) {
    const uint32_t view = 0x002374C0;
    for (uint32_t i = 0; i < 32; i++) {
        WF(view + i * 4, 0.0f);
    }
    for (uint32_t i = 0; i < 4; i++) {
        WF(view + i * 0x14, 1);
    }
    WF(view + 0x3C, 1);
    for (uint32_t i = 0; i < 3; i++) {
        WF(view + 0x40 + i * 4, 1);
        WF(view + 0x50 + i * 4, 1);
        WF(view + 0x60 + i * 4, 1);
    }
    WF(view + 0x70, rndf(0, 100));
    WF(view + 0x74, rndf(0, 5));
    a[0] = arena(16);
    WF(a[0], rndf(-20, 20));
    WF(a[0] + 4, rndf(-20, 20));
    WF(a[0] + 8, rndf(-5, 50));
    WF(a[0] + 12, rndf(0, 3));
    a[1] = fbits(rndf(0, 100));
}

#define SEED(a) seed_(a)
