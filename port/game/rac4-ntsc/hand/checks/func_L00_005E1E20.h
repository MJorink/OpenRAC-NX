// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* The falling particles around a camera that is turned any way: cells of a size, a view a few of them deep, some
 * particles falling and the others free. */
static void seed_(uint32_t*) {
    const uint32_t snow = 0x00270EC0u, view = 0x0022C880u, display = 0x0023C640u;
    const float cell = rndf(600, 1500), far = cell * rndf(1.0f, 2.4f);
    const uint32_t used = rnd(4) ? rnd(200) : 0;
    uint32_t link[2] = {snow + 0x3EC0, snow + 0x3EC4};

    for (uint32_t i = 0; i < 0x180; i += 4) {
        WF(snow + i, rndf(-1, 1));
    }
    for (uint32_t i = 0; i < 0x150; i += 4) {
        WF(view + i, rndf(-1, 1));
    }
    for (int k = 0; k < 2; k++) {  // two turns: about z, then about x
        const uint32_t m = k ? view + 0xC0 : view;
        const float a = rndf(-3, 3), b = rndf(-3, 3);  // tangents of half the angles
        const float ca = (1 - a * a) / (1 + a * a), sa = 2 * a / (1 + a * a);
        const float cb = (1 - b * b) / (1 + b * b), sb = 2 * b / (1 + b * b);
        const float turn[4][4] = {
            {ca, sa * cb, sa * sb, 0},
            {-sa, ca * cb, ca * sb, 0},
            {0, -sb, cb, 0},
            {0, 0, 0, 1},
        };
        for (int i = 0; i < 16; i++) {
            WF(m + 4 * i, turn[i / 4][i % 4]);
        }
    }
    for (int i = 0; i < 3; i++) {
        WF(view + 0x140 + 4 * i, rnd(4) ? rndf(50, 900) : rndf(-20, 5));
        WF(snow + 0x120 + 4 * i, rndf(-0.1f, 1.1f) * 8 * cell);
        WF(snow + 0x3EF0 + 4 * i, rndf(-0.7f, 0.7f));
    }
    WF(snow + 0x150, rndf(0.3f, 0.8f));
    WF(snow + 0x154, rndf(0.3f, 0.8f));
    WF(snow + 0x158, rndf(10, 100));
    WF(snow + 0x15C, far);
    for (int i = 0; i < 4; i++) {
        W32(snow + 0x160 + 4 * i, static_cast<uint32_t>(next64()));
    }
    WF(snow + 0x170, rndf(0, 1.2f));
    WF(snow + 0x174, rndf(0, 1.2f));
    const uint32_t now = rnd(100000);
    W32(snow + 0x17C, now);
    W32(0x0021DDB8, now + rnd(4));
    for (uint32_t i = 0; i < 490; i++) {
        const uint32_t p = snow + 0x180 + 0x20 * i;
        const int to = i >= used;
        for (int k = 0; k < 4; k++) {
            WF(p + 4 * k, rndf(-1, 1));
        }
        W32(link[to], p);
        link[to] = p + 0x10;
        W32(p + 0x14, rnd(3) ? 0 : static_cast<uint32_t>(next64()));
        W16(p + 0x18, rnd(4096));
        for (int k = 0; k < 3; k++) {
            W8(p + 0x1A + k, rnd(12) - 4);
        }
    }
    W32(link[0], 0);
    W32(link[1], 0);
    WF(snow + 0x3EC8, cell);
    WF(snow + 0x3ECC, 8 * cell);
    WF(snow + 0x3ED0, 1 / cell);
    WF(snow + 0x3ED4, 1 / (8 * cell));
    WF(snow + 0x3ED8, rndf(0, 1));
    W16(snow + 0x3EE0, rnd(4) ? 0x3FFF : rnd(0x4000));
    for (uint32_t i = 0x3F00; i < 0x3F28; i += 4) {
        WF(snow + i, rndf(0.5f, 40));
    }
    for (uint32_t i = 0; i < 64; i++) {
        W8(0x00274DF0 + i, 0);
    }
    for (uint32_t i = 0xA0; i < 0x218; i += 4) {
        WF(display + i, rndf(100, 2000));
    }
    WF(0x00223060, rndf(-3, 3));
    WF(0x00223064, rndf(-3, 3));
    W32(0x00222EE0, 0x01840000u);
}

#define SEED(a) seed_(a)
