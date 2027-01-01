/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The line query's bounds (common/lib/coll_line.c): which lines reach the game's own copy, how an
 * overlong one is cut, and which mobys the query is told to pass by.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "game/common/lib/coll_line.h"
#include "openrac/guest.h"

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_guest_sp = 0x01FF0000u;

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp = (openrac_guest_sp - size) & ~15u;
    return openrac_guest_sp;
}

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "coll line check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

enum {
    FROM = 0x1000,
    TO = 0x1010,
    HIT = 0x2000,
    MOBYS = 0x3000,
    MOBY = 0x100,
    ANSWER = 77
};

/* The calls that reached the query, and the last one's end. */
static int calls, last_to;
static float reached[4];

static int query(int from, int to, int flags, int moby, int x) {
    CHECK(from == FROM && flags == 1 && moby == 2 && x == 3);
    ++calls;
    last_to = to;

    for (int i = 0; i < 4; ++i) {
        reached[i] = GREF(float, (gaddr)to + 4u * (gaddr)i);
    }

    return ANSWER;
}

static int line(float x, float y, float z) {
    const float to[4] = {x, y, z, 5.0f};

    for (int i = 0; i < 4; ++i) {
        GREF(float, FROM + 4 * i) = 0.0f;
        GREF(float, TO + 4 * i) = to[i];
    }

    return openrac_coll_line(query, FROM, TO, 1, 2, 3);
}

static void moby(int n, float x, float radius, uint32_t collision) {
    const gaddr m = MOBYS + MOBY * (gaddr)n;

    GREF(float, m) = x;
    GREF(float, m + 12u) = radius;
    GREF(uint32_t, m + 0x98u) = collision;
    GREF(uint32_t, m + 0xA0u) = 1u;
}

static uint32_t met(int n) {
    return GREF(uint32_t, MOBYS + MOBY * (gaddr)n + 0xA0u);
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);

    /* A line the scratchpad holds goes as it is, up to the last cell. */
    CHECK(line(300.0f, -300.0f, 392.0f) == ANSWER && calls == 1 && last_to == TO);

    /* A longer one is cut to 248 cells on the same way, its fourth word kept. */
    CHECK(line(1000.0f, -2000.0f, 1000.0f) == ANSWER && calls == 2 && last_to != TO);
    CHECK(fabsf(reached[0] - 248.0f) < 0.01f && fabsf(reached[1] + 496.0f) < 0.01f);
    CHECK(fabsf(reached[2] - 248.0f) < 0.01f && reached[3] == 5.0f);

    /* An end that is not finite is a miss that never reaches the query. */
    CHECK(line(NAN, 0.0f, 0.0f) == 0 && line(0.0f, INFINITY, 0.0f) == 0 && calls == 2);

    /* Only a moby with collision and an unbounded sphere is marked as met. */
    GREF(int32_t, HIT + 0x10) = 40;
    moby(0, 1.0f, 2.0f, 9u);
    moby(1, NAN, 2.0f, 9u);
    moby(2, 1.0f, INFINITY, 9u);
    moby(3, NAN, 2.0f, 0u);
    openrac_coll_line_skip_unbounded(MOBYS, MOBYS + 4 * MOBY, HIT);
    CHECK(met(0) == 1u && met(1) == 41u && met(2) == 41u && met(3) == 1u);

    /* A stopped query, no table and one outside the memory change nothing. */
    moby(1, NAN, 2.0f, 9u);
    GREF(int32_t, HIT + 0x10) = -1;
    openrac_coll_line_skip_unbounded(MOBYS, MOBYS + 4 * MOBY, HIT);
    GREF(int32_t, HIT + 0x10) = 40;
    openrac_coll_line_skip_unbounded(0, MOBYS, HIT);
    openrac_coll_line_skip_unbounded(MOBYS, openrac_guest_ram_size + MOBY, HIT);
    CHECK(met(1) == 1u);

    puts("coll line: whole, cut and refused lines, and unbounded mobys passed by");
    return 0;
}
