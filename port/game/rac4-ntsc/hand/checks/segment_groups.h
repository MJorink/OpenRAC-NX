// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A list of up to three mesh groups around (100, 100, 100) and a segment through them. The routine parks seven
 * registers in the scratchpad at 0x3F00, which is no result: both sides start and end with zeros there. */
#define NO_VU0_PROGRAMS  // the registers its programs keep are no one's here
constexpr uint32_t kLanes = 0x01FA0000u, kParked = 0x70003F00u, kParkedBytes = 0x70;

static void group_seed(uint32_t* a) {
    const uint32_t list = 0x01500000, meshes = 0x01510000;
    const int groups = rnd(5);
    W32(0x00222320, rnd(12) ? list : 0);
    W32(list, groups);
    for (int g = 0; g < 5; ++g) {
        const uint32_t e = list + 0x10 + 0x10 * g, mesh = meshes + 0x1000 * g;
        const int vertices = 3 + rnd(9), faces = 1 + rnd(12);
        for (int k = 0; k < 3; ++k) {
            W16(e + 2 * k, rnd(12) ? 6400 + static_cast<int>(rnd(600)) - 300 : rnd(0x10000));
        }
        W16(e + 6, rnd(12) ? 100 + rnd(500) : rnd(0x10000));
        W8(e + 8, faces);
        W8(e + 9, rnd(256));
        W16(e + 10, vertices);
        W32(e + 12, mesh);
        for (int v = 0; v < 14; ++v) {
            for (int k = 0; k < 3; ++k) {
                W16(mesh + 8 * v + 2 * k, 6400 + static_cast<int>(rnd(1200)) - 600);
            }
            W16(mesh + 8 * v + 6, rnd(0x10000));
        }
        for (int f = 0; f <= faces; ++f) {
            W32(mesh + 8 * vertices + 4 * f, rnd(vertices) | rnd(vertices) << 8 | rnd(vertices) << 16 | rnd(256) << 24);
        }
    }
    a[0] = 0x01520000;
    a[1] = 0x01520010;
    for (int k = 0; k < 8; ++k) {
        WF(a[0] + 4 * k, 100 + rndf(-9, 9));
    }
    for (uint32_t i = 0; i < kParkedBytes; i += 4) {
        W32(kParked + i, 0);
    }
    for (int k = 0; k < 5; ++k) {
        WF(kLanes + 4 * k, rndf(-8, 8));
    }
}

template <typename Registers>
static void lanes_in(Registers& vf) {
    for (int k = 0; k < 5; ++k) {
        memcpy(reinterpret_cast<uint8_t*>(vf[25 + k].data()) + 12, openrac_guest_base + kLanes + 4 * k, 4);
    }
}

template <typename Registers>
static void lanes_out(uint8_t* ram, const Registers& vf) {
    for (int k = 0; k < 5; ++k) {
        memcpy(ram + kLanes + 4 * k, reinterpret_cast<const uint8_t*>(vf[25 + k].data()) + 12, 4);
    }
}

#define SEED(a) group_seed(a)
#define VU0_BEFORE(vf) lanes_in(vf)
#define AFTER_DISC(ram, vf)                                                                        \
    lanes_out(ram, vf);                                                                            \
    memset(disc.memory.scratchpad(kParked - kScratchpad), 0, kParkedBytes)
