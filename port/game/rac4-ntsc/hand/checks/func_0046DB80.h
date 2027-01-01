// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "joints.h"
/* A list: the offset of its numbers, which rise, all of joints that are there, and -1. */
static uint32_t list_(uint32_t at, int first, int end) {
    const uint32_t numbers = 2 * rnd(8);
    uint32_t n = at + numbers + 4;
    W16(at, numbers);
    for (int joint = first; joint < end; ++joint) {
        if (rnd(3) == 0 || (joint == end - 1 && n == at + numbers + 4)) {
            W8(n++, joint);
        }
    }
    W8(n, 0xFF);
    return at;
}
static void seed_(uint32_t* a) {
    joints(a, 1);
    a[0] = rnd(8);
    const int end = a[0] + a[1];
    a[2] = rnd(3) ? list_(0x01810000u, a[0], end) : 0;
    a[3] = a[2] && rnd(2) ? list_(0x01811000u, a[0], end) : 0;
}
#define SEED(a) seed_(a)
#define AFTER_DISC(ram, vf) VU0_MARKS_APART(ram, vf)
