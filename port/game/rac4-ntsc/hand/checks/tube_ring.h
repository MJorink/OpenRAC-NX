// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* What the first routine leaves in VU0's registers is a static of the C, at 0x01FA0000. */
#define TUBE 0x01FA0000u

static void seed_(uint32_t* a) {
    for (int i = 0; i < 18; i++) {
        WF(TUBE + 4 * i, rndf(-4, 4));
    }
    a[0] = 1 + rnd(20);
    for (int i = 5; i < 8; i++) {
        const float f = rndf(-4, 4);
        memcpy(&a[i], &f, 4);
    }
}

template <typename Registers>
static void registers(Registers& vf) {
    for (int i = 0; i < 4; i++) {
        memcpy(vf[20 + i].data(), mem(TUBE + 16 * i), 16);
    }
    const float c = *reinterpret_cast<float*>(mem(TUBE + 0x40)), s = *reinterpret_cast<float*>(mem(TUBE + 0x44));
    const float row[2][2] = {{c, -s}, {s, c}};
    memcpy(vf[30].data(), row[0], 8);
    memcpy(vf[31].data(), row[1], 8);
}

#define SEED(a) seed_(a)
#define VU0_BEFORE(vf) registers(vf)
