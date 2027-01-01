// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A moby among up to 7 volumes, whose matrices put it inside about as often as outside. */
static void seed_(uint32_t* a) {
    const uint32_t boxes = 0x01810000u, lights = 0x01820000u;
    const uint32_t count = 1 + rnd(8);

    a[0] = 0x01830000u;
    W32(0x002213B0, lights);
    W32(0x002213B4, count);
    W32(0x002213B8, rnd(12) ? boxes : 0);
    for (uint32_t i = 0; i < 3; i++) {
        WF(a[0] + 0x10 + 4 * i, rndf(-3, 3));
    }
    for (uint32_t n = 0; n < count; n++) {
        const float k = rnd(3) ? 0.6f : 0.15f;
        for (uint32_t i = 0; i < 16; i++) {
            WF(boxes + 64 * n + 4 * i, rndf(-k, k));
        }
        W16(lights + 2 * n, 0x40 + 0x90 * n);
    }
}

#define SEED(a) seed_(a)
