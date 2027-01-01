// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "joints.h"
/* No joints at all, one time in eight. */
static void seed_(uint32_t* a) {
    joints(a, 1);
    a[1] = rnd(8) ? a[1] : 0;
    a[2] = fbits(rndf(0, 1));
}
#define SEED(a) seed_(a)
