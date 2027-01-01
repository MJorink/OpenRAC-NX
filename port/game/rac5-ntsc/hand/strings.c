/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The C library's string routines that the console has written by hand, with operations on 128
 * bits: the decompilation has no C for them. The shared library answers the others (libraries.tsv). */
#include "ee_helpers.h"

/* strcat (0x01EC63AC) */
char* strcat(char* destination, const char* source) {
    char* to = destination;

    while (*to != 0) {
        to++;
    }

    do {
        *to++ = *source;
    } while (*source++ != 0);

    return destination;
}

/* strncat (0x01EC6A28): at most `count` characters, and always an end. */
char* strncat(char* destination, const char* source, unsigned int count) {
    char* to = destination;

    while (*to != 0) {
        to++;
    }

    while (count-- != 0 && *source != 0) {
        *to++ = *source++;
    }

    *to = 0;

    return destination;
}

/* memmove (0x01EC61F8): the two areas can overlap. */
void* memmove(void* destination, const void* source, unsigned int count) {
    unsigned char* to = destination;
    const unsigned char* from = source;

    if (to < from || to >= from + count) {
        while (count-- != 0) {
            *to++ = *from++;
        }
    } else {
        while (count-- != 0) {
            to[count] = from[count];
        }
    }

    return destination;
}
