// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A point near a volume of each kind: a box, a sphere, a cylinder, a pill, and a kind there is none of. */
static void seed_(uint32_t* a) {
    const uint32_t shape = 0x01810000u, index = rnd(3), kind = rnd(9) ? 3 + rnd(5) : rnd(10);
    const uint32_t size = kind == 7 ? 0x90 : 0x80, at = shape + size * index;

    W32(0x002224E0, shape);
    W32(0x002224FC, shape);
    W32(0x00222504, shape);
    W32(0x0022250C, shape);
    a[0] = 0x01820000u;
    a[1] = 0x01821000u;
    a[2] = fbits(rndf(0, 1));
    W32(a[1] + 0x10, kind);
    W32(a[1] + 0x14, index);
    for (uint32_t i = 0; i < 4; i++) {
        const float centre = rndf(-5, 5);
        WF(at + 0x30 + 4 * i, centre);
        WF(a[0] + 4 * i, centre + rndf(-1.5f, 1.5f));
        for (uint32_t k = 0; k < 4; k++) {
            if (i < 3) {
                WF(at + 0x10 * i + 4 * k, (i == k ? 1.0f : 0.0f) + rndf(-0.3f, 0.3f));
            }
            WF(at + 0x40 + 0x10 * i + 4 * k, (i == k ? 1.0f : 0.0f) + rndf(-0.3f, 0.3f));
        }
    }
    if (kind == 7) {
        WF(at + 0x80, rndf(0.2f, 1.2f));
    }
}

#define SEED(a) seed_(a)
