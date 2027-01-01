/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A class with a table of entries. */
#define SEED(a)                                                                                    \
    do {                                                                                           \
        uint32_t table = arena(16), entries = arena(16);                                           \
        (a)[0] = rnd(5) ? rnd(16) : 0u - 1 - rnd(9);                                               \
        W32((a)[1] + 0x1C, table);                                                                 \
        for (int i = 0; i < 16; i++) {                                                             \
            W32(table + 4 + 4 * i, entries + 8 * i);                                               \
            W16(entries + 8 * i, rnd(0x10000));                                                    \
        }                                                                                          \
    } while (0)
