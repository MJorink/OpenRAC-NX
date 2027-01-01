/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The hidden Sly 2 demo (port/game/rac3-pal/host/sly_demo.c): the port does not have it, so its
 * screen says so and ends, in the boot program and in frontbin. Every other text is the game's. No
 * disc data. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game_protos.h"
#include "openrac/game_host.h"
#include "rac3_version.h"

/* Prints the line of a failed check and ends the test with 1. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define TEXT_SLY_DEMO 0x1700
#define TEXT_OTHER 0x1701
#define MESSAGE_SCREEN_ON RAC3_ADDR(0x001D568Cu)
#define STRINGS 0x1000u

void func_003824A8(void);
void func_003820C8__frontbin(void);
int func_003823D0(int id);
int func_00381FF0__frontbin(int id);

uint8_t* openrac_guest_base;

static int notes;

uint64_t openrac_guest_cache_generation(void) {
    return 1;
}

/* The one string region of the test: each literal goes to its start. */
gaddr openrac_guest_string(const char* s, size_t size) {
    memcpy(G(STRINGS), s, size);
    return STRINGS;
}

void openrac_game_note(const char* message) {
    CHECK(strstr(message, "Sly 2") != NULL);
    ++notes;
}

/* The game's own look-ups: a number no string has. */
int func_003823D0__game(int a0) {
    return a0 + 1;
}

int func_00381FF0__frontbin__game(int a0) {
    return a0 + 2;
}

int main(void) {
    static uint8_t memory[0x200000];

    openrac_guest_base = memory;

    /* The demo's start ends the message screen, once for each program. */
    GREF(int32_t, MESSAGE_SCREEN_ON) = 1;
    func_003824A8();
    CHECK(GREF(int32_t, MESSAGE_SCREEN_ON) == 0 && notes == 1);

    GREF(int32_t, MESSAGE_SCREEN_ON) = 1;
    func_003820C8__frontbin();
    CHECK(GREF(int32_t, MESSAGE_SCREEN_ON) == 0 && notes == 2);

    /* Only the demo's own text is the port's. */
    CHECK(strstr((const char*)G((gaddr)func_003823D0(TEXT_SLY_DEMO)), "not part of OpenRAC"));
    CHECK(
        strstr((const char*)G((gaddr)func_00381FF0__frontbin(TEXT_SLY_DEMO)), "not part of OpenRAC")
    );
    CHECK(func_003823D0(TEXT_OTHER) == TEXT_OTHER + 1);
    CHECK(func_00381FF0__frontbin(TEXT_OTHER) == TEXT_OTHER + 2);

    return 0;
}
