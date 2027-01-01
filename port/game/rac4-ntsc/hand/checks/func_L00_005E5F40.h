// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A moby and up to four volumes round it, their matrices a scale and a shift. */
static void volumes(uint32_t* a) {
    const uint32_t count = rnd(5);
    a[0] = 0x01810000u;
    a[1] = 0x01820000u;
    for (uint32_t k = 0; k < 3; k++) {
        WF(a[0] + 0x10 + 4 * k, rndf(-20, 20));
    }
    W8(a[1] + 0x4B, count);
    for (uint32_t n = 1; n <= count; n++) {
        const uint32_t v = a[1] + 0x60 * n;
        for (uint32_t k = 0; k < 16; k++) {
            WF(v + 4 * k, k == 15 ? 1.0f : k >= 12 ? rndf(-0.5f, 0.5f) : k % 5 ? rndf(-0.01f, 0.01f) : rndf(0.01f, 0.08f));
        }
    }
}
#define SEED(a) volumes(a)
