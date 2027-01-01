// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Half the time a camera with small numbers, so that points are inside its view too. */
static void camera_seed(uint32_t* a) {
    if (rnd(2)) {
        for (int i = 0; i < 16; ++i) {
            WF(a[0] + 0x30 + 4 * i, rndf(-1, 1));
        }
        for (int i = 0; i < 4; ++i) {
            WF(a[1] + 4 * i, rndf(-1, 1));
        }
    }
    if (rnd(4) == 0) {
        a[2] = 0;
    }
}

#define SEED(a) camera_seed(a)
