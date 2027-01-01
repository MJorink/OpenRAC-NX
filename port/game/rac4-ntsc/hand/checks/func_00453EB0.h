/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A handle whose slot has its serial number half the time. */
#define SEED(a)                                                                                    \
    do {                                                                                           \
        uint32_t slots = arena(16), serial = rnd(1024), slot = rnd(4) ? rnd(63) : 63;              \
        W32(0x0021FCC0, slots);                                                                    \
        W16(slots + slot * 0x80 + 0x58, rnd(2) ? serial : rnd(0x10000));                           \
        (a)[0] = rnd(0x10000) << 16 | serial << 6 | slot;                                          \
    } while (0)
