/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The C library's reading of a number from a text (newlib's strtod and atof), done by the port. The
 * console returns a double in one integer register, so the matching C has these three as functions of
 * ints: translated, the script reader (func_004FD268) and the online settings had 0 or the low half of
 * the double for every number.
 */
#include <fenv.h>
#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "openrac/guest.h"

/* A number's longest text here: what is past it only adds digits no double holds. */
enum { LONGEST = 136 };

/** Whether `c` is a decimal digit. */
static int is_digit(char c) {
    return c >= '0' && c <= '9';
}

/* 0x00120E00, _strtod_r: the number at the start of `text`; `end`, when it is not null, gets the
 * address after it, or `text` when there is none. Decimal only, as newlib's of the time. Its sums have
 * no denormals, nor the smallest normal number, and its minus is a subtraction from zero: -0.0 reads
 * as 0.0. */
double func_00120E00(gaddr reent, gaddr text, gaddr end) {
    char number[LONGEST + 1];
    int length = 0;
    int digits = 0;
    int dropped = 0; /* digits before the point that `number` has no room for */
    int exponent = 0;
    gaddr at = text;
    gaddr after = text;
    double value = 0.0;
    char c = GREF(char, at);

    (void)reent;

    while (c == ' ' || (c >= '\t' && c <= '\r')) {
        c = GREF(char, ++at);
    }

    const int negative = c == '-';

    if (c == '-' || c == '+') {
        c = GREF(char, ++at);
    }

    for (int point = 0; is_digit(c) || (c == '.' && !point); c = GREF(char, ++at)) {
        point |= c == '.';
        digits += c != '.';

        if (length < LONGEST - 16) {
            number[length++] = c;
        } else {
            dropped += !point;
        }
    }

    if (digits > 0) {
        after = at;

        if (c == 'e' || c == 'E') {
            const char sign = GREF(char, at + 1);
            gaddr power = at + 1 + (sign == '-' || sign == '+');

            if (is_digit(GREF(char, power))) {
                for (; is_digit(GREF(char, power)); power++) {
                    exponent = exponent < 1000 ? exponent * 10 + GREF(char, power) - '0' : exponent;
                }

                exponent = sign == '-' ? -exponent : exponent;
                after = power;
            }
        }

        snprintf(number + length, sizeof number - (size_t)length, "e%d", exponent + dropped);

        /* The game's thread cuts its sums; the library's double is the nearest one. */
        const int mode = fegetround();

        fesetround(FE_TONEAREST);
        value = strtod(number, NULL);
        fesetround(mode);
        value = value <= DBL_MIN ? 0.0 : value;
        value = negative ? 0.0 - value : value;
    }

    if (end != 0) {
        GREF(gaddr, end) = after;
    }

    return value;
}

/* 0x00121CF8, strtod. */
double func_00121CF8(gaddr text, gaddr end) {
    return func_00120E00(0, text, end);
}

/* 0x0011EB70, atof. */
double func_0011EB70(gaddr text) {
    return func_00120E00(0, text, 0);
}
