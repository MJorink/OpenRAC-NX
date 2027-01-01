/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
#ifndef OPENRAC_EE_NUMBER_H
#define OPENRAC_EE_NUMBER_H

#include <stdint.h>
#include <string.h>

/*
 * A number of the game's memory for the host's arithmetic. The EE has no infinity and no NaN: a word whose
 * exponent is 255 (0x7FFFFFFF is what it divides by zero to) is a large number there, and nothing on the host.
 * This gives the host's largest number of its sign for one. The game's thread cuts toward zero, where a sum or a
 * product of numbers that are finite stays finite: a routine that reads its numbers through this and divides with
 * openrac_ps2_div makes no NaN. What openrac_ps2_div gives is to be read through this too.
 */
static inline float openrac_ee_number(float x) {
    uint32_t bits;

    memcpy(&bits, &x, 4);

    if ((bits & 0x7F800000u) == 0x7F800000u) {
        bits = (bits & 0x80000000u) | 0x7F7FFFFFu;
        memcpy(&x, &bits, 4);
    }

    return x;
}

#endif
