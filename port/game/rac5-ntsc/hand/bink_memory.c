/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Bink's own routines to copy and to fill memory. The matching C has the console's operations on
 * 128 bits, which the host's compiler does not read. */
#include "ee_helpers.h"

typedef struct {
    unsigned long value;
} __attribute__((packed)) EightBytes;

/* radmemcpy (0x01EAF900): from the first byte on, so that a table can move down over itself. */
void radmemcpy(void* destination, const void* source, unsigned int count) {
    unsigned char* to = destination;
    const unsigned char* from = source;

    for (; count >= 8; count -= 8) {
        ((EightBytes*)to)->value = ((const EightBytes*)from)->value;
        to += 8;
        from += 8;
    }

    while (count-- != 0) {
        *to++ = *from++;
    }
}

/* Fills with the first bytes of `pattern`, which repeats every two bytes. */
static __inline__ void Fill(unsigned char* to, unsigned long pattern, unsigned int count) {
    for (; count >= 8; count -= 8) {
        ((EightBytes*)to)->value = pattern;
        to += 8;
    }

    for (; count != 0; count--) {
        *to++ = pattern;
        pattern >>= 8;
    }
}

/* radmemset (0x01EB0148) */
void radmemset(void* destination, int value, unsigned int count) {
    Fill(destination, (value & 0xFF) * 0x0101010101010101UL, count);
}

/* radmemset16 (0x01EB0378): `count` is in 16-bit values. */
void radmemset16(void* destination, int value, unsigned int count) {
    Fill(destination, (value & 0xFFFF) * 0x0001000100010001UL, count * 2);
}
