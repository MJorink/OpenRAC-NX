/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's strtod and atof (host/numbers.c) on game memory with no disc. */
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/guest.h"

double func_0011EB70(gaddr text);
double func_00121CF8(gaddr text, gaddr end);

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;

#define CHECK(value)                                                                               \
    do {                                                                                           \
        if (!(value)) {                                                                            \
            fprintf(stderr, "rac4 numbers check failed at line %d\n", __LINE__);                   \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

#define Z50 "00000000000000000000000000000000000000000000000000"

int main(void) {
    static const struct {
        const char* text;
        double value;
        unsigned int length;
    } NUMBERS[] = {
        {"0.5)", 0.5, 3},     {" -12.25 x", -12.25, 7}, {".1", 0.1, 2},     {"7.", 7.0, 2},
        {"1.2.3", 1.2, 3},    {"2e3", 2000.0, 3},       {"2e", 2.0, 1},     {"3E-2f", 0.03, 4},
        {"0x10", 0.0, 1},     {"-", 0.0, 0},            {"inf", 0.0, 0},    {"", 0.0, 0},
        {"+1e99999", 1e300 * 1e300, 8},
        /* No denormals, and a minus is a subtraction from zero. */
        {"-0.0", 0.0, 4},     {"1e-310", 0.0, 6},
        /* Digits past the ones kept count. */
        {"1" Z50 Z50 Z50 "e-150", 1.0, 156},
    };
    const gaddr text = 0x00200000u, end = 0x00200100u;

    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    /* As the game's thread runs: the answer is the nearest double all the same, and the mode stays. */
    fesetround(FE_TOWARDZERO);

    for (size_t i = 0; i < sizeof NUMBERS / sizeof NUMBERS[0]; i++) {
        strcpy((char*)G(text), NUMBERS[i].text);

        const double value = func_00121CF8(text, end);

        CHECK(memcmp(&value, &NUMBERS[i].value, sizeof value) == 0);
        CHECK(GREF(gaddr, end) == text + NUMBERS[i].length);
    }

    CHECK(fegetround() == FE_TOWARDZERO);
    strcpy((char*)G(text), "0.1");
    CHECK(func_0011EB70(text) == 0.1);
    fesetround(FE_TONEAREST);
    free(openrac_guest_base);
    puts("rac4 numbers: ok");
    return 0;
}
