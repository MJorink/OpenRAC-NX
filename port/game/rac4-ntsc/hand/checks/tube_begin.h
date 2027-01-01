// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* What the routine leaves in VU0's registers is a static of the C, at 0x01FA0000. */
template <typename Registers>
static void after(uint8_t* ram, const Registers& vf) {
    uint8_t* tube = ram + 0x01FA0000u;
    for (int i = 0; i < 4; i++) {
        memcpy(tube + 16 * i, vf[20 + i].data(), 16);
    }
    memcpy(tube + 0x40, vf[31].data() + 1, 4);
    memcpy(tube + 0x44, vf[31].data(), 4);
}

#define AFTER_DISC(ram, vf) after(ram, vf)
#define SEED(a)                                                                                    \
    do {                                                                                           \
        const float angle[2] = {rndf(-1, 1), rndf(-1, 1)};                                         \
        memcpy(&(a)[1], angle, 8);                                                                 \
    } while (0)
