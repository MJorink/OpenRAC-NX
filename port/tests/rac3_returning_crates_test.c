/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The putting away of a crate a gun takes in (port/game/rac3-pal/host/returning_crates.c), with the
 * game fix off and on. The game's own function is the test's, and writes what the disc's does. No
 * disc data. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game_protos.h"
#include "openrac/game_host.h"

/* Prints the line of a failed check and ends the test with 1. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define CRATE 0x1000u
#define VARIABLES 0x2000u
#define VARIABLES_BYTES 0x140u
#define MOBY_STATE 0x20u
#define MOBY_VARIABLES 0x68u
#define MISSION 0xB0u
#define COMES_BACK 0xF8u
#define WAIT 0xF9u
#define PUT_AWAY 6
#define NEVER 255

void func_L01_0033D0E8(gaddr crate);

uint8_t* openrac_guest_base;

static unsigned char fix_on;

/* The one fix the host C asks for. */
const unsigned char* openrac_game_fix(const char* key) {
    CHECK(strcmp(key, "fix_returning_crates") == 0);
    return &fix_on;
}

/* The game's function: the crate is put away, marked, and waits for ever. */
void func_L01_0033D0E8__game(gaddr a0) {
    CHECK(a0 == CRATE);
    GREF(uint8_t, CRATE + MOBY_STATE) = PUT_AWAY;
    GREF(uint8_t, VARIABLES + COMES_BACK) = 1;
    GREF(uint8_t, VARIABLES + WAIT) = NEVER;
}

/* Puts away a crate of a mission (or of none) that had `mark`, and returns the mark it is left with. */
static int mark_after(int on, int32_t mission, uint8_t mark) {
    fix_on = (unsigned char)on;
    memset(G(CRATE), 0, 0x100);
    memset(G(VARIABLES), 0, VARIABLES_BYTES);
    GREF(gaddr, CRATE + MOBY_VARIABLES) = VARIABLES;
    GREF(int32_t, VARIABLES + MISSION) = mission;
    GREF(uint8_t, VARIABLES + COMES_BACK) = mark;

    func_L01_0033D0E8(CRATE);

    /* It is put away for good either way, and stays the mission's. */
    CHECK(GREF(uint8_t, CRATE + MOBY_STATE) == PUT_AWAY);
    CHECK(GREF(uint8_t, VARIABLES + WAIT) == NEVER);
    CHECK(GREF(int32_t, VARIABLES + MISSION) == mission);

    return GREF(uint8_t, VARIABLES + COMES_BACK);
}

int main(void) {
    static uint8_t memory[0x4000];

    openrac_guest_base = memory;

    /* Off: the game's mark stays, on every crate. */
    CHECK(mark_after(0, -2, 0) == 1);
    CHECK(mark_after(0, 0, 0) == 1);

    /* On: a mission's crate keeps the mark it had, also one the level places to come back. */
    CHECK(mark_after(1, -2, 0) == 0);
    CHECK(mark_after(1, -2, 1) == 1);

    /* On, a crate of no mission: as the game has it. */
    CHECK(mark_after(1, 0, 0) == 1);

    puts("rac3_returning_crates_test: ok");

    return 0;
}
