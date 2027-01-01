/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Where the online library's random bytes start from. The disc's routine reads the processor's cycle
 * counter and its Random register, and adds up whatever the argument registers held: chance, as far as the
 * console had any. The port asks the system for the same number of bytes. */
#define _CRT_RAND_S
#include <stdio.h>
#include <stdlib.h>

#include "openrac/guest.h"

#define WORDS 14

void func_01EA9C98(gaddr pool);

/* 0x01EA9C98: 14 words of chance at `pool`, for the hash of 0x01EA9D28. */
void func_01EA9C98(gaddr pool) {
#ifdef _WIN32
    for (unsigned i = 0; i < WORDS; i++) {
        unsigned int word = 0;

        rand_s(&word);
        ((unsigned int*)G(pool))[i] = word;
    }
#else
    FILE* chance = fopen("/dev/urandom", "rb");

    if (chance != NULL) {
        (void)!fread(G(pool), 4, WORDS, chance);
        fclose(chance);
    }
#endif
}
