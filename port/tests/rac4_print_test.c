/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's sprintf and snprintf (host/print.c) on game memory with no disc. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/guest.h"

int func_0011D920(gaddr buffer, gaddr format, ...);
int func_0011D878(gaddr buffer, unsigned int size, gaddr format, ...);

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;

#define CHECK(value)                                                                               \
    do {                                                                                           \
        if (!(value)) {                                                                            \
            fprintf(stderr, "rac4 print check failed at line %d\n", __LINE__);                     \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    const gaddr out = 0x00200000u, format = 0x00200100u, word = 0x00200200u;

    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    strcpy((char*)G(format), "%s %d/%d %.1f");
    strcpy((char*)G(word), "Ammo");

    /* The strings are game addresses; a float comes as a double. */
    CHECK(func_0011D920(out, format, word, 7, 20, 1.5) == 13);
    CHECK(strcmp((char*)G(out), "Ammo 7/20 1.5") == 0);

    /* Cut at its room: no end, and -1. */
    memset(G(out), 0x55, 16);
    strcpy((char*)G(format), "%s%d");
    CHECK(func_0011D878(out, 8, format, word, 123) == 7);
    CHECK(strcmp((char*)G(out), "Ammo123") == 0);
    memset(G(out), 0x55, 16);
    CHECK(func_0011D878(out, 4, format, word, 123) == -1);
    CHECK(memcmp(G(out), "Ammo\x55", 5) == 0);

    free(openrac_guest_base);
    puts("rac4 print: ok");
    return 0;
}
