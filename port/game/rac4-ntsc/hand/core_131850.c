/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * libgcc's float to unsigned int (fptoui): toward zero, a negative number 0, one of 2^32 and more the largest. The
 * matching C takes the float apart with libgcc's __unpack_f, which the port has no other use for. An exponent of 255
 * is an infinity here, or no number at all (0), as in all of libgcc. */
#include "common.h"

u32 func_00131850(f32 value) {
    f32 given = value;
    u32 bits = *(u32 *)&given;
    s32 exponent = (s32)(bits >> 23 & 0xFF) - 0x7F;
    u32 fraction = (bits & 0x7FFFFF) | 0x800000;

    if (bits >> 31 || exponent < 0 || (exponent == 0x80 && (bits & 0x7FFFFF) != 0)) {
        return 0;
    }

    if (exponent >= 32) {
        return 0xFFFFFFFF;
    }

    return exponent > 23 ? fraction << (exponent - 23) : fraction >> (23 - exponent);
}
