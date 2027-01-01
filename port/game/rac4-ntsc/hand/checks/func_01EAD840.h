/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A number of any length up to 4096 bits, 0 at times, and a shift. */
#define SEED(a)                                                                                    \
    do {                                                                                           \
        uint32_t words = rnd(8) ? rnd(129) : 0;                                                    \
        for (uint32_t i = 0; i < 128; i++) {                                                       \
            W32((a)[0] + 4 * i, i < words ? (rnd(4) ? next64() : 0) : 0);                          \
        }                                                                                          \
        (a)[1] = rnd(4096);                                                                        \
    } while (0)
