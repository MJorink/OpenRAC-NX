// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* The line query's (func_00441088.h) without the grid of cells: a few mobys along a line, and room for the touches. VU0
 * starts zero: the C does not take the caller's lanes. */
#include "vu0_memory_apart.h"
#define VU0_BEFORE(vf)                                                                             \
    for (int k = 1; k < 32; ++k)                                                                   \
    memset(reinterpret_cast<uint8_t*>(vf[k].data()), 0, 16)

static void seed_(uint32_t* a) {
    uint32_t joints = 0x01600000, mobys = 0x01620000;
    uint32_t from = 0x01700000, to = 0x01700100, damage = 0x01700200, coll = 0x01710000;
    uint32_t lists = 0x002480E0 + 0x4000;
    int stamp = rnd(40) == 0 ? -5 : 10;
    W32(0x239750, stamp);
    W32(0x239754, rnd(64));
    W32(0x2213F4, mobys);
    float p[3], q[3];
    const int shape = rnd(6);
    for (int k = 0; k < 3; ++k) {
        p[k] = 102 + rndf(-5, 5);
        q[k] = 102 + rndf(-5, 5);
        if (shape == 0) {
            q[k] = p[k] + rndf(-0.3f, 0.3f);
        }
    }
    if (shape == 1) {
        q[0] = p[0], q[1] = p[1];
    }
    if (shape == 2) {
        q[rnd(2)] += rndf(-25, 25);
    }
    if (shape == 3 && rnd(6) == 0) {
        q[rnd(2)] += rndf(900, 1500);  // more cells than it keeps
    }
    if (rnd(30) == 0) {
        memcpy(q, p, sizeof p);
    }
    if (rnd(40) == 0) {
        p[rnd(3)] = rnd(2) ? -1.0f : 1030.0f;
    }
    for (int k = 0; k < 4; ++k) {
        WF(from + 4 * k, k < 3 ? p[k] : 1);
        WF(to + 4 * k, k < 3 ? q[k] : 1);
    }
    for (int y = 4; y < 9; ++y) {
        for (int x = 4; x < 9; ++x) {
            W16(0x002480E0 + 4 * x + 256 * y, 0);
            W8(0x002480E0 + 4 * x + 256 * y + 2, rnd(8) ? 4 : 0);
        }
    }
    for (int i = 0; i < 4; ++i) {
        W16(lists + 2 * i, i);
    }
    for (int i = 0; i < 4; ++i) {
        uint32_t m = mobys + 0x100 * i, c = coll + 0x1000 * i;
        float t = rndf(0, 1), at[3];
        for (int k = 0; k < 3; ++k) {
            at[k] = p[k] + (q[k] - p[k]) * t + rndf(-1, 1);
        }
        for (int k = 0; k < 3; ++k) {
            WF(m + 4 * k, at[k] * 1024);
        }
        WF(m + 12, rndf(300, 4000));
        for (int k = 0; k < 3; ++k) {
            WF(m + 0x10 + 4 * k, at[k]);
        }
        WF(m + 0x70, rndf(0.5f, 1.5f));
        W32(m + 0x58, joints + 0x400 * i);
        W16(m + 0x34, rnd(3) ? 0x4000 : 0);
        W32(m + 0x98, rnd(8) ? c : 0);
        W32(m + 0x9C, rnd(4) ? (rnd(2) ? 0 : rnd(16)) : 0x80000000u);
        W32(m + 0xA0, rnd(8) ? 0 : 11);
        W8(m + 0x2C, rnd(2) ? 0xFF : rnd(64));
        for (int r = 0; r < 3; ++r) {
            for (int k = 0; k < 4; ++k) {
                WF(m + 0xC0 + 16 * r + 4 * k, (r == k) + rndf(-0.2f, 0.2f));
            }
        }
        int meshed = rnd(2) ? 0x40 : 0;
        W16(c, rnd(3) ? 0 : 8);
        W16(c + 2, rnd(3) ? 0 : 8);
        W32(c + 4, rnd(8) ? 0x100 : 0);
        W32(c + 8, 4 * (1 + rnd(8)));
        W32(c + 12, meshed);
        for (int s = 0; s < 6; ++s) {
            uint32_t u = c + 0x10 + 0x20 * s;
            int type = rnd(5);
            WF(u, 0);
            WF(u + 4, rndf(100, 2000));
            WF(u + 8, 0);
            WF(u + 12, rndf(100, 900));
            W8(u, type);
            W8(u + 1, 0);
            W16(u + 2, (s == 5 ? 0x8000 : 0) | rnd(4));
            if (type == 2) {
                W32(u + 4, rnd(8));
            }
            if (type != 1 && type != 2 && type != 3) {
                W16(u + 4, rnd(8));
                W16(u + 6, rnd(8));
            }
            for (int k = 0; k < 3; ++k) {
                WF(u + 16 + 4 * k, rndf(-700, 700));
            }
            WF(u + 28, rndf(100, 900));
        }
        uint32_t base = c + (R32(c + 4) ? 0x110 : 0x10);
        for (int v = 0; v < 8; ++v) {
            for (int k = 0; k < 3; ++k) {
                W16(base + 8 * v + 2 * k, (int)rnd(3000) - 1500);
            }
            W16(base + 8 * v + 6, rnd(0x10000));
        }
        for (int f = 0; f < 9; ++f) {
            W32(base + 0x40 + 4 * f, rnd(8) | rnd(8) << 8 | rnd(8) << 16 | rnd(256) << 24);
        }
    }
    for (int i = 0; i < 4 * 0x400; i += 4) {
        WF(joints + i, rndf(-800, 800));
    }
    for (int i = 0; i < 0x30; i += 4) {
        W32(damage + i, rnd(1000));
    }
    W32(damage + 0x1C, rnd(8));
    for (int i = 0; i < 64; ++i) {
        W32(0x2397C0 + i * 0x40 + 0x24, rnd(256));
        W32(0x2397C0 + i * 0x40 + 0x2C, rnd(8));
        W32(0x2397C0 + i * 0x40 + 0x3C, mobys + rnd(4) * 0x100);
    }
    a[0] = from;
    a[1] = to;
    a[2] = (rnd(4) ? 0 : 1) | (rnd(6) ? 0 : 2) | (rnd(2) ? 4 : 0) | (rnd(5) ? 0 : 8)
           | (rnd(2) ? 0x1000 : 0) | (rnd(3) ? 0x10 : 0) | (rnd(8) ? 0 : 0x2000) | (rnd(4) ? 0 : 0x20) | (rnd(2) ? 0x80 : 0) | rnd(4) << 8;
    a[3] = rnd(4) ? 0 : mobys + 0x100 * rnd(4);
    a[4] = rnd(3) == 0 ? 0 : damage;
    a[5] = 0x01730000;
}

#define SEED(a) seed_(a)
