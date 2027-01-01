// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Up to 3 mobys, each with a class of up to 6 points and segments (as rac3-pal's func_003D1708__frontbin.h).
 * Nobody reads the w of a header's axis; retail leaves a register's old one there for a moby's own axis. */
static void after_(uint8_t* ram) {
    uint32_t at = 0x01830000u, count, moby, kind;
    uint16_t flags;

    for (uint32_t k = 0; k < R32(0x00221444); k++) {
        memcpy(&count, ram + at, 4);
        if (count == 0) {
            return;
        }
        memcpy(&moby, ram + 0x00265BE0 + 8 * k, 4);
        memcpy(&flags, ram + moby + 0x36, 2);
        if ((flags & 0x40) != 0 && ram[moby + 0x77] == 0) {
            memset(ram + at + 0x1C, 0, 4);
        }
        at += 0x30;
        for (; count != 0; count--) {
            memcpy(&kind, ram + at, 4);
            at += kind ? 0x30 : 0x20;
        }
    }
}

#define AFTER_DISC(ram, vf) after_(ram)

static void seed_(uint32_t* a) {
    W32(0x00221444, 1 + rnd(3));
    for (uint32_t k = 0; k < 3; k++) {
        const uint32_t moby = 0x01810000u + 0x400 * k, type = moby + 0x200, joints = 0x01828000u + 0x400 * k;
        uint32_t shape = 0x01820000u + 0x400 * k;
        const uint32_t n = 1 + rnd(6);

        W32(0x00265BE0 + 8 * k, moby);
        W16(0x00265BE4 + 8 * k, rnd(0x2000));
        W16(0x00265BE6 + 8 * k, rnd(0x10000));
        for (uint32_t i = 0; i < 0x100; i += 4) {
            WF(moby + i, rndf(-4, 4));
        }
        for (uint32_t i = 0; i < 0x200; i += 4) {
            WF(joints + i, rndf(-4, 4));
        }
        W32(moby + 0x24, type);
        W16(moby + 0x36, rnd(0x10000));
        W32(moby + 0x58, joints);
        W8(moby + 0x77, rnd(2) ? rnd(8) : 0);
        W8(type + 0xF, rnd(4));
        W32(type + 0x14, shape + 16u * *mem(type + 0xF));
        for (uint32_t i = 0; i < n; i++) {
            const bool line = rnd(2);
            W8(shape, line);
            W8(shape + 1, i == n - 1);
            if (line) {
                W16(shape + 4, rnd(8));
                W16(shape + 6, rnd(8));
                for (uint32_t j = 8; j < 16; j += 4) {
                    W32(shape + j, rnd(2) ? 0u - rnd(0x1000) - 1 : rnd(0x1000));
                }
            } else {
                W32(shape + 4, rnd(8));
            }
            for (uint32_t j = 16; j < (line ? 48 : 32); j += 4) {
                WF(shape + j, rndf(-10, 10));
            }
            shape += line ? 48 : 32;
        }
    }
    for (uint32_t i = 0; i < 0x80; i += 4) {
        WF(0x00242780 + i, rndf(-10, 10));
    }
    a[0] = 0x01830000u;
    a[1] = 0x1000 + rnd(1200);
}

#define SEED(a) seed_(a)
