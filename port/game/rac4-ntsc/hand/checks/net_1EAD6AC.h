// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_01EAD6AC: two numbers of 128 words, equal or parting at one word. */
static void numbers(uint32_t* a) {
    a[0] = arena();
    a[1] = arena();
    memmove(mem(a[1]), mem(a[0]), 512);
    if (rnd(4)) {
        W32(a[1] + 4 * rnd(128), rnd(2) ? next64() : 0x80000000u);
    }
}
#define SEED(a) numbers(a)
