/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's split of a moby's colour (hand-written assembly in the decompilation), in C. */
#include "common.h"

/* moby_get_colour: the red, green and blue of the colour at +0x3C. */
void func_004700C8(u8 *moby, u32 *red, u32 *green, u32 *blue) {
    u32 colour = *(u32 *)(moby + 0x3C);

    *red = colour & 0xFF;
    *green = (colour >> 8) & 0xFF;
    *blue = (colour >> 16) & 0xFF;
}
