// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A sphere and a point near it. */
static void sphere(uint32_t* a) {
    a[0] = arena();
    a[1] = arena();
    for (uint32_t k = 0; k < 3; k++) {
        const float centre = rndf(-100, 100);
        WF(a[1] + 4 * k, centre);
        WF(a[0] + 4 * k, centre + rndf(-4, 4));
    }
    WF(a[1] + 12, rndf(0, 8));
}
#define SEED(a) sphere(a)
