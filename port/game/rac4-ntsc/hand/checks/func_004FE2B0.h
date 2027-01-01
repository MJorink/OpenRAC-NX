/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Two quaternions, near each other or not, and a part. */
#define SEED(a)                                                                                    \
    do {                                                                                           \
        (a)[0] = arena(16);                                                                        \
        (a)[1] = arena(16);                                                                        \
        for (int i = 0; i < 4; i++) {                                                              \
            WF((a)[0] + 4 * i, rndf(-1, 1));                                                       \
            WF((a)[1] + 4 * i, rndf(-1, 1));                                                       \
        }                                                                                          \
        float part = rndf(0, 1);                                                                   \
        memcpy(&(a)[2], &part, 4);                                                                 \
    } while (0)
