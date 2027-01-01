// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Two points about 0.001 apart. */
static void points(uint32_t* a) {
    a[0] = arena();
    a[1] = arena();
    for (uint32_t k = 0; k < 3; k++) {
        const float at = rndf(-4, 4);
        WF(a[0] + 4 * k, at);
        WF(a[1] + 4 * k, at + (rnd(3) ? rndf(-0.0012f, 0.0012f) : 0));
    }
}
#define SEED(a) points(a)
