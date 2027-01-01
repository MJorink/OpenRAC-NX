/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A plane, a light and up to 32 points; the w VU0 leaves in the points is 0. */
static void seed_(uint32_t* a) {
    a[1] = 1 + rnd(32);
    for (int i = 0; i < 3; i++) {
        WF(a[0] + 4 * i, rndf(-1, 1));
        WF(0x00221BA0 + 4 * i, rndf(-3, 3));
        WF(0x00221BB0 + 4 * i, rndf(-1, 1));
    }
    WF(a[0] + 12, rndf(-50, 50));
    WF(0x00221BAC, 0.5f);
    WF(0x00221BBC, 0);
    for (int i = 0; i < 64 * 4; i++) {
        WF(0x70000000 + 4 * i, rndf(-100, 100));
    }
}

#define SEED(a) seed_(a)
#define VU0_BEFORE(vf)                                                                             \
    for (int k = 1; k < 32; k++)                                                                   \
    vf[k] = {}
