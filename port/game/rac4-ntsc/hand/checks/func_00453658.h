/* SPDX-License-Identifier: GPL-3.0-or-later */
/* An even address and an even count of bytes. */
#define SEED(a) ((a)[0] = arena(16) + 2 * rnd(8), (a)[1] = 16 + 2 * rnd(60))
