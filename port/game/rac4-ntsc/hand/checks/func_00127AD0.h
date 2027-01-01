// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A thread that is dormant most times: func_00126AA0 fills in its record, whose third and fourth words are its stack. */
#define SEED(a) (a[0] = rnd(64), a[1] = static_cast<uint32_t>(next64()))
#define RETURNS(at, n, r) ((at) == 0x1275F0 ? rnd(8) == 0 : (at) == 0x126AA0 ? rnd(8) - 1 : rnd(8))
#define WRITES(at, n, args, ram)                                                                   \
    do {                                                                                           \
        if ((at) == 0x126AA0) {                                                                    \
            const uint32_t record[4] = {(trial_seed >> 16) % 8 == 0 ? 4u : 0x10u, 0, kArena + 0x20000, 0x1000}; \
            memcpy((ram) + (args)[1], record, 16);                                                 \
        }                                                                                          \
    } while (0)
