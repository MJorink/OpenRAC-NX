/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The Hovership's steering step (port/game/rac3-pal/host/hovership.c) on a stack earlier calls left
 * values on. The game's own step is the test's: it reads the push's w and the turn's fourth row where
 * the C has them and where the disc's code has them, whose frame also holds the saved registers. No
 * disc data. In multiplayer the test runs the map's own turn on a used stack. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game_protos.h"

/* The turn needs no moby, grid or level data. Catch any call to those parts of trig.c. */
#define UNUSED_RELINK(name)                                                                        \
    void name(int moby, int cells) {                                                               \
        (void)moby;                                                                                \
        (void)cells;                                                                               \
        abort();                                                                                   \
    }
UNUSED_RELINK(func_003C7D10)
UNUSED_RELINK(func_003C7958__frontbin)
UNUSED_RELINK(func_L01_0043C430)
UNUSED_RELINK(mp_func_L39_005ACFD0)
#define MP_MAP_VU0(m, c, s, e, e2, q, q4, t, mo, k, r, a, g) UNUSED_RELINK(mp_func_L##m##_##g)
#include "mp_maps.h"
#include "trig.c"

/* No scene is playing during the turn. */
void rac3_scene60_pose(gaddr moby, Rac3Scene60Copy copy) {
    (void)moby;
    (void)copy;
    abort();
}

/* The turn takes both addresses from its caller. */
gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    (void)address;
    abort();
}

/* Prints the line of a failed check and ends the test with 1. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define SHIP 0x1000u
#define STACK_POINTER 0x8000u
/* The step's frame as the C's translation has it, and as the console's code has it. */
#define C_FRAME 0xD0u
#define DISC_FRAME 0x150u
/* In both: the push's w, and the turn's fourth row. */
#define PUSH_W 0x6Cu
#define TURN_ROW_4 0xA0u

int func_L18_00352350(gaddr ship);

uint8_t* openrac_guest_base;
gaddr openrac_guest_sp = STACK_POINTER;

static unsigned step_frame;
static int steps;

/* The game's step: the numbers it reads and never sets are 0. */
int func_L18_00352350__game(gaddr ship) {
    const gaddr frame = openrac_guest_sp - step_frame;

    CHECK(ship == SHIP);
    CHECK(GREF(uint32_t, frame + PUSH_W) == 0);

    /* The row's x, y, z and w. */
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(GREF(uint32_t, frame + TURN_ROW_4 + 4u * i) == 0);
    }

    return ++steps;
}

/* With a neutral stick and w left at one, the push is exactly the turn's fourth row
 * (seen in game code: hover_vehicle_fly and vec4_transform). */
static void test_multiplayer_turn(void (*rows)(gaddr, gaddr), void (*turn)(gaddr, gaddr)) {
    const gaddr angles = STACK_POINTER - C_FRAME;
    /* A previous call left a push well above the ship's speed limit. */
    const float stale[4] = {3, 4, 0, 0};
    const float neutral[4] = {0, 0, 0, 1};
    const float heading[4] = {0, 0, 1, 0};
    float basis[3][4];
    const gaddr matrix = angles + sizeof heading;
    const gaddr fourth = matrix + sizeof basis;

    memcpy(G(angles), heading, sizeof heading);
    memcpy(G(fourth), stale, sizeof stale);
    memcpy(G(fourth + sizeof stale), stale, sizeof stale);

    /* The three-row routine must leave the next quadword alone. */
    rows(matrix, angles);
    CHECK(!memcmp(G(fourth), stale, sizeof stale));
    memcpy(basis, G(matrix), sizeof basis);
    memset(G(matrix), 0, sizeof basis);

    /* The ship gets the same turn with no translation. */
    turn(matrix, angles);
    CHECK(!memcmp(G(matrix), basis, sizeof basis));
    CHECK(!memcmp(G(fourth), neutral, sizeof neutral));
    CHECK(!memcmp(G(fourth + sizeof stale), stale, sizeof stale));
}

/* Check the stack wrapper and the multiplayer matrix independently. */
int main(void) {
    static uint8_t memory[0x10000];
    const unsigned frames[] = {C_FRAME, DISC_FRAME};

    openrac_guest_base = memory;

    /* The step from C, then from the disc's code. */
    for (int i = 0; i < 2; ++i) {
        memset(memory, 0xA5, sizeof memory);
        step_frame = frames[i];
        CHECK(func_L18_00352350(SHIP) == i + 1);

        /* The caller's frame above it and the stack below it are left as they were. */
        CHECK(GREF(uint32_t, STACK_POINTER) == 0xA5A5A5A5u);
        CHECK(GREF(uint32_t, STACK_POINTER - DISC_FRAME - 4u) == 0xA5A5A5A5u);
    }

    test_multiplayer_turn(mp_func_L39_00590CD8, mp_func_L39_00590CF8);
#define MP_MAP_VU0(m, c, s, e, e2, ...)                                                            \
    test_multiplayer_turn(mp_func_L##m##_##e, mp_func_L##m##_##e2);
#include "mp_maps.h"

    puts("rac3_hovership_test: ok");
    return 0;
}
