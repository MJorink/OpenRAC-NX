// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A moby with its variables and two players, each with a moby. */
static void seed_(uint32_t* a) {
    const uint32_t vars = arena(16);

    W32(a[0] + 0xAC, vars);
    W32(vars + 0x18, rnd(1200));
    W32(vars + 0x14, rnd(2) ? R32(vars + 0x18) / 60 : rnd(20));
    for (int p = 1; p < 3; p++) {
        a[p] = arena(16);
        for (int k = 0; k < 4; k++) {
            WF(a[p] + 0xA0 + 4 * k, rnd(20) ? rndf(-50, 50) : 0.0f);
        }
        W32(a[p] + 0x2EF0, arena(16));
        W32(a[p] + 0x2F00, arena(16));
    }
}

#define SEED(a) seed_(a)
// func_0046C978 gives a joint's place.
#define WRITES(at, n, args, ram)                                                                   \
    do {                                                                                           \
        if ((at) == 0x00587A98) {                                                                  \
            for (uint32_t k = 0; k < 4; k++) {                                                     \
                const float f = (float)((n) * 7 + k) - 3.5f;                                       \
                memcpy((ram) + (args)[2] + 4 * k, &f, 4);                                          \
            }                                                                                      \
        }                                                                                          \
    } while (0)
// sprintf's number is a double, which C hands on in a float register: its arguments are not compared.
#define TAKES_NOTHING(at) ((at) == 0x0011D920)
