// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A grid of cells and a few mobys around the capsule. VU0 starts zero: the C does not take the caller's lanes. */
#include "vu0_memory_apart.h"
#define VU0_BEFORE(vf)                                                                             \
    for (int k = 1; k < 32; ++k)                                                                   \
    memset(reinterpret_cast<uint8_t*>(vf[k].data()), 0, 16)

static void seed_(uint32_t* a) {
    uint32_t grid = 0x01500000, joints = 0x01600000, mobys = 0x01620000;
    uint32_t pos = 0x01700000, coll = 0x01710000, lists = 0x0024DCE0 + 0x4000;
    W32(0x0023EB40, grid);
    W32(0x0023EB50, 5);
    W32(0x00222454, mobys);
    // world: cells 4 units wide around (100,100,100)
    W16(grid, 24);
    W16(grid + 2, 3);
    for (int z = 0; z < 3; ++z) {
        W16(grid + 4 + 2 * z, 0x40 / 4);
    }
    W16(grid + 0x40, 24);
    W16(grid + 0x42, 3);
    for (int y = 0; y < 3; ++y) {
        W32(grid + 0x44 + 4 * y, 0x80);
    }
    W16(grid + 0x80, 24);
    W16(grid + 0x82, 3);
    for (int x = 0; x < 3; ++x) {
        uint32_t off = 0x400 + 0x400 * x;
        W32(grid + 0x84 + 4 * x, rnd(6) ? (off << 8 | 0x30) : 0);
        uint32_t d = grid + off;
        int verts = 3 + rnd(12), faces = 1 + rnd(10), quads = rnd(faces + 1);
        W8(d, faces);
        W8(d + 1, 0);
        W8(d + 2, verts);
        W8(d + 3, quads);
        for (int i = 0; i < verts + 1; ++i) {
            W32(d + 4 + 4 * i,
                rnd(1024) | rnd(1024) << 10 | (rnd(256) + (rnd(2) ? 0 : 3968)) % 4096 << 20);
        }
        uint32_t f = d + 4 + 4 * verts;
        for (int i = 0; i < faces; ++i) {
            W32(f + 4 * i, rnd(verts) | rnd(verts) << 8 | rnd(verts) << 16 | rnd(256) << 24);
        }
        for (int i = 0; i < quads; ++i) {
            W8(f + 4 * faces + i, rnd(verts));
        }
    }
    float px = 101 + rndf(-2, 2), py = 101 + rndf(-2, 2), pz = 101 + rndf(-2, 2);
    WF(pos, px);
    WF(pos + 4, py);
    WF(pos + 8, pz);
    WF(pos + 12, 1);
    // mobys: a few, listed in the 16-unit cells around
    for (int y = 4; y < 9; ++y) {
        for (int x = 4; x < 9; ++x) {
            W16(0x0024DCE0 + 4 * x + 256 * y, 0);
            W8(0x0024DCE0 + 4 * x + 256 * y + 2, x == 6 && y == 6 ? 4 : 0);
        }
    }
    for (int i = 0; i < 4; ++i) {
        W16(lists + 2 * i, i);
    }
    for (int i = 0; i < 4; ++i) {
        uint32_t m = mobys + 0x100 * i, c = coll + 0x1000 * i;
        WF(m, px * 1024 + rndf(-1500, 1500));
        WF(m + 4, py * 1024 + rndf(-1500, 1500));
        WF(m + 8, pz * 1024 + rndf(-1500, 1500));
        WF(m + 12, rndf(100, 3000));
        WF(m + 0x10, px + rndf(-1, 1));
        WF(m + 0x14, py + rndf(-1, 1));
        WF(m + 0x18, pz + rndf(-1, 1));
        WF(m + 0x70, rndf(0.5f, 1.5f));
        W32(m + 0x58, joints + 0x400 * i);
        W32(m + 0x98, rnd(8) ? c : 0);
        W32(m + 0x9C, rnd(4) ? rnd(16) : 0x80000000u);
        W32(m + 0xA0, rnd(8) ? 0 : 6);
        for (int r = 0; r < 3; ++r) {
            for (int k = 0; k < 4; ++k) {
                WF(m + 0xC0 + 16 * r + 4 * k, (r == k) + rndf(-0.2f, 0.2f));
            }
        }
        int meshed = rnd(2) ? 0x40 : 0;
        W16(c, rnd(3) ? 0 : 8);
        W16(c + 2, rnd(3) ? 0 : 8);
        W32(c + 4, 0x100);
        W32(c + 8, 4 * (1 + rnd(8)));
        W32(c + 12, meshed);
        for (int s = 0; s < 6; ++s) {
            uint32_t p = c + 0x10 + 0x20 * s;
            int type = rnd(5);
            WF(p, 0);
            WF(p + 4, rndf(100, 900));
            WF(p + 8, 0);
            WF(p + 12, rndf(100, 900));
            W8(p, type);
            W8(p + 1, 0);
            W16(p + 2, (s == 5 ? 0x8000 : 0) | rnd(4));
            if (type == 2) {
                W32(p + 4, rnd(8));
            }
            if (type != 1 && type != 2 && type != 3) {
                W16(p + 4, rnd(8));
                W16(p + 6, rnd(8));
            }
            for (int k = 0; k < 3; ++k) {
                WF(p + 16 + 4 * k, rndf(-700, 700));
            }
            WF(p + 28, rndf(100, 900));
        }
        // mesh: vertices after the shapes, then faces
        for (int v = 0; v < 8; ++v) {
            for (int k = 0; k < 3; ++k) {
                W16(c + 0x110 + 8 * v + 2 * k, (int)rnd(1600) - 800);
            }
            W16(c + 0x110 + 8 * v + 6, rnd(0x10000));
        }
        for (int f = 0; f < 9; ++f) {
            W32(c + 0x150 + 4 * f, rnd(8) | rnd(8) << 8 | rnd(8) << 16 | rnd(256) << 24);
        }
    }
    for (int i = 0; i < 4 * 0x400; i += 4) {
        WF(joints + i, rndf(-800, 800));
    }
    float r = rndf(0.2f, 2), h = rndf(0.1f, 2);
    a[0] = pos;
    a[1] = (rnd(4) ? 0 : rnd(0x4000)) | (rnd(5) == 0);
    a[2] = rnd(4) ? 0 : mobys;
    memcpy(&a[3], &r, 4);
    memcpy(&a[4], &h, 4);
}

#define SEED(a) seed_(a)
