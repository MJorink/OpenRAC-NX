/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A sound by its handle, in C (hand-written assembly in the original). */
#include "common.h"

extern u8 *D_0021FCC0; /* the sound slots, 0x80 bytes each */

/* The slot of the sound with this handle (the slot's number in the low six bits, a serial number
 * above), or 0 when another sound has the slot by now. Slot 63 is no slot. */
u8 *func_00453EB0(s32 handle) {
    s32 index = handle & 0x3F;
    s32 serial = (handle & 0xFFFF) >> 6;
    u8 *slot;

    if (index == 0x3F) {
        return 0;
    }

    slot = D_0021FCC0 + index * 0x80;
    return *(s16 *)(slot + 0x58) == serial ? slot : 0;
}
