/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's joints and places (game/rac4-ntsc/host/moby_anim.c) on frames, joints and mobys made
 * up here: the guest memory is an array, and no disc is read. What each case expects is worked out
 * from the layout the file states: which row, column and frame a value comes from, whose joint
 * takes it, and where a turned, scaled point lands. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/guest.h"

void func_0046DC80(float t);
void func_0046DEF8(float t, float weight);
void func_0046E0E0(gaddr out, int count, gaddr joints);
void func_0046E2F0(gaddr matrices, gaddr inverses, int count);
void func_004706F0(gaddr moby);

/* The game's own functions a moby's place calls. */
void func_00470410(gaddr moby, int cells);
void func_0046EDD8(gaddr moby);

uint8_t* openrac_guest_base;

static int cell_moves, cells_given, joints_made;

/* Fails the program with the line of the check that did not hold. */
static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 moby_anim check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

void func_00470410(gaddr moby, int cells) {
    (void)moby;
    ++cell_moves;
    cells_given = cells;
}

void func_0046EDD8(gaddr moby) {
    (void)moby;
    ++joints_made;
}

#define JOINT(n) (0x70000000u + (gaddr)(n) * 0x40u)
#define HEAD 0x70002000u
#define FRAME 0x70003000u
#define NEXT_FRAME 0x70003800u

enum {
    ROTATION = 0x00,
    SCALE = 0x10,
    TRANSLATION = 0x20,
    REST = 0x30
};

static void set(gaddr at, float x, float y, float z, float w) {
    const float v[4] = {x, y, z, w};

    memcpy(G(at), v, sizeof v);
}

static int is(gaddr at, float x, float y, float z, float w) {
    const float want[4] = {x, y, z, w};
    float have[4];

    memcpy(have, G(at), sizeof have);

    for (int i = 0; i < 4; ++i) {
        /* One part in a million of the value, or of 1. */
        if (fabsf(have[i] - want[i]) > 1e-6f * fmaxf(1.0f, fabsf(want[i]))) {
            fprintf(stderr, "0x%08X[%d]: %g, not %g\n", at, i, (double)have[i], (double)want[i]);
            return 0;
        }
    }

    return 1;
}

/* A byte of an order: the kind of row, which of its last four and which of its eight values. */
enum {
    CONSTANT = 0,
    STEPS = 1,
    WHOLE = 2,
    ZERO = 3
};

#define NAME(kind, row, column) (uint8_t)((kind) | (column) << 2 | (row) << 5)

static const float kUnit = 65536.0f; /* a 16-bit value is the upper half of a word */

/* Two rotations in one order, then a scale order and a translation order. Five rows are read: one
 * of whole values, one constant, one of steps over a constant row, and two constant ones. */
static void set_frames(int first) {
    uint8_t* head = G(HEAD);
    uint8_t* at;

    memset(head, 0, 0x1000);
    head[3] = 4; /* constant rows */
    head[4] = 3; /* orders */
    head[5] = 1; /* rows of whole values */
    head[6] = (uint8_t)first;
    head[7] = 4;  /* joints */
    head[8] = 1;  /* orders of rotations */
    head[9] = 1;  /* of scales */
    head[10] = 1; /* of translations */

    for (int row = 0; row < 4; ++row) {
        for (int i = 0; i < 8; ++i) {
            GREF(int16_t, HEAD + 0x10u + (gaddr)(16 * row + 2 * i)) =
                (int16_t)(1000 * (row + 1) + i);
        }
    }

    at = head + 0x10 + 4 * 16;

    const uint8_t orders[3][8] = {
        {NAME(WHOLE, 0, 0),
         NAME(WHOLE, 0, 1),
         NAME(WHOLE, 0, 2),
         NAME(WHOLE, 0, 3),
         NAME(CONSTANT, 0, 4),
         NAME(CONSTANT, 0, 5),
         NAME(CONSTANT, 0, 6),
         ZERO},
        /* The fourth and the eighth byte are joints' numbers. */
        {NAME(STEPS, 0, 0),
         NAME(STEPS, 0, 1),
         NAME(STEPS, 0, 2),
         1,
         NAME(STEPS, 0, 7),
         ZERO,
         ZERO,
         2},
        {NAME(CONSTANT, 1, 0),
         NAME(CONSTANT, 1, 1),
         NAME(CONSTANT, 1, 2),
         3,
         NAME(CONSTANT, 2, 0),
         NAME(CONSTANT, 2, 1),
         NAME(CONSTANT, 2, 2),
         3},
    };
    const uint8_t kinds[5] = {0x18, 0x00, 0x08, 0x00, 0x00};

    memcpy(at, orders, sizeof orders);
    memcpy(at + sizeof orders, kinds, sizeof kinds);

    for (int i = 0; i < 8; ++i) {
        GREF(int16_t, FRAME + (gaddr)(2 * i)) = (int16_t)(100 * i);
        GREF(int16_t, NEXT_FRAME + (gaddr)(2 * i)) = (int16_t)(100 * i + 40);
        GREF(int8_t, FRAME + 16u + (gaddr)i) = (int8_t)-i;
        GREF(int8_t, NEXT_FRAME + 16u + (gaddr)i) = (int8_t)(-i + 4);
    }
}

/* A frame a quarter of the way to the next. */
static void test_decode(void) {
    memset(G(JOINT(0)), 0, 8 * 0x40);
    set_frames(1);
    func_0046DC80(0.25f);

    CHECK(is(JOINT(1) + ROTATION, 10 * kUnit, 110 * kUnit, 210 * kUnit, 310 * kUnit));
    CHECK(is(JOINT(2) + ROTATION, 1004 * kUnit, 1005 * kUnit, 1006 * kUnit, 0));
    /* A step is four units, over the row it is read with (the second constant one). */
    CHECK(is(JOINT(1) + SCALE, 2004 * kUnit, 2001 * kUnit, 1998 * kUnit, 0));
    CHECK(is(JOINT(2) + SCALE, 1983 * kUnit, 0, 0, 0));
    /* The joint that comes twice keeps the later. */
    CHECK(is(JOINT(3) + TRANSLATION, 4000 * kUnit, 4001 * kUnit, 4002 * kUnit, 0));
    CHECK(is(JOINT(0) + ROTATION, 0, 0, 0, 0));
}

/* The same frame, half of it over the joints there are. */
static void test_decode_over(void) {
    memset(G(JOINT(0)), 0, 8 * 0x40);
    set_frames(1);

    for (int n = 1; n < 5; ++n) {
        set(JOINT(n) + ROTATION, -200 * kUnit, 0, 0, -400 * kUnit);
        set(JOINT(n) + SCALE, 8 * kUnit, 8 * kUnit, 8 * kUnit, 8);
        set(JOINT(n) + REST, 600 * kUnit, 700 * kUnit, 800 * kUnit, 0);
    }

    GREF(uint8_t, JOINT(2) + 0x3Du) = 1; /* left alone */
    func_0046DEF8(0.25f, 0.5f);

    /* The new rotation points the other way, so its negative is nearer. */
    CHECK(is(JOINT(1) + ROTATION, -105 * kUnit, -55 * kUnit, -105 * kUnit, -355 * kUnit));
    CHECK(is(JOINT(1) + SCALE, 1006 * kUnit, 1004.5f * kUnit, 1003 * kUnit, 4));
    CHECK(is(JOINT(1) + TRANSLATION, 300 * kUnit, 350 * kUnit, 400 * kUnit, 0));
    CHECK(is(JOINT(2) + ROTATION, -200 * kUnit, 0, 0, -400 * kUnit));
    CHECK(is(JOINT(2) + SCALE, 8 * kUnit, 8 * kUnit, 8 * kUnit, 8));
    /* A joint no order names goes to a scale of 1 (0x1000); a named one to its new translation. */
    CHECK(is(JOINT(3) + SCALE, 2052 * kUnit, 2052 * kUnit, 2052 * kUnit, 4));
    CHECK(is(JOINT(3) + TRANSLATION, 2000 * kUnit, 2000.5f * kUnit, 2001 * kUnit, 0));
}

static void set_joint(int n, float z, float w, float scale, float x, uint8_t parent) {
    set(JOINT(n) + ROTATION, 0, 0, z, w);
    set(JOINT(n) + SCALE, scale * 0x1p28f, scale * 0x1p28f, scale * 0x1p28f, 0);
    set(JOINT(n) + TRANSLATION, x * kUnit, 0, 0, 0);
    GREF(uint8_t, JOINT(n) + 0x3Cu) = parent;
}

/* An arm of four: each a step along x from its parent, the second turned a quarter about z. */
static void test_chain(void) {
    const gaddr out = 0x00100000u;

    set_joint(0, 0, 2, 1, 3, 0x7F);       /* no parent; the rotation's length does not matter */
    set_joint(1, 0.5f, 0.5f, 2, 1, 0x80); /* its children take its scale */
    set_joint(2, 0, 1, 1, 1, 1);          /* so its step is twice as long */
    set_joint(3, 0, 1, 5, 1, 0);          /* its own scale does not move it */
    func_0046E0E0(out, 4, JOINT(0));

    CHECK(
        is(out + 0x00u, 1, 0, 0, 0) && is(out + 0x10u, 0, 1, 0, 0) && is(out + 0x20u, 0, 0, 1, 0)
    );
    CHECK(is(out + 0x30u, 3, 0, 0, 1));
    CHECK(
        is(out + 0x40u, 0, -2, 0, 0) && is(out + 0x50u, 2, 0, 0, 0) && is(out + 0x60u, 0, 0, 2, 0)
    );
    CHECK(is(out + 0x70u, 4, 0, 0, 1));
    CHECK(is(out + 0x80u, 0, -2, 0, 0) && is(out + 0xB0u, 4, -2, 0, 1));
    CHECK(is(out + 0xC0u, 5, 0, 0, 0) && is(out + 0xF0u, 4, 0, 0, 1));
    CHECK(memcmp(G(out), G(JOINT(0)), 4 * 0x40) == 0);
}

/* A joint's matrix times its inverse bind matrix, whose three rows are columns. */
static void test_skin(void) {
    const gaddr matrices = 0x00100000u, inverses = 0x00101000u;

    set(matrices + 0x00u, 0, -1, 0, 0);
    set(matrices + 0x10u, 1, 0, 0, 0);
    set(matrices + 0x20u, 0, 0, 1, 0);
    set(matrices + 0x30u, 10, 20, 30, 1);
    set(inverses + 0x00u, 1, 0, 0, -5);
    set(inverses + 0x10u, 0, 1, 0, 6);
    set(inverses + 0x20u, 0, 0, 1, 7);
    func_0046E2F0(matrices, inverses, 1);

    CHECK(is(JOINT(0) + 0x00u, 0, -1, 0, 0) && is(JOINT(0) + 0x10u, 1, 0, 0, 0));
    CHECK(is(JOINT(0) + 0x30u, 16, 25, 37, 1));

    func_0046E2F0(matrices, inverses, 0);
    CHECK(is(JOINT(0) + 0x00u, 1, 0, 0, 0) && is(JOINT(0) + 0x30u, 0, 0, 0, 1));
}

/* A moby turned a quarter about z, twice its size, in the grid. */
static void test_place(void) {
    const gaddr moby = 0x00102000u, sequence = 0x00102200u, layer = 0x00102300u, over = 0x00102400u;

    memset(G(moby), 0, 0x400);
    set(moby + 0x10u, 100, 200, 5, 0);
    set(moby + 0xF0u, 0, 0, 1.57079637f, 0);
    GREF(float, moby + 0x70u) = 2.0f;
    GREF(int8_t, moby + 0x56u) = -1; /* the sequence is a new one */
    GREF(gaddr, moby + 0x40u) = sequence;
    set(sequence, 1024, 0, 512, 2048);
    GREF(uint32_t, moby + 0x98u) = 1;
    func_004706F0(moby);

    CHECK(
        is(moby + 0xC0u, 0, 1, 0, 0) && is(moby + 0xD0u, -1, 0, 0, 0)
        && is(moby + 0xE0u, 0, 0, 1, 0)
    );
    CHECK(is(moby, 102400, 206848, 6144, 4096));
    CHECK(GREF(int8_t, moby + 0x56u) == 0 && is(moby + 0x80u, 1024, 0, 512, 2048));
    CHECK(GREF(int16_t, moby + 0x94u) == 1);
    /* (102400 -+ 4096) / 16384 is 6 and 6; (206848 -+ 4096) / 16384 is 12 and 12. */
    CHECK(cell_moves == 1 && cells_given == 0x0C060C06);
    CHECK(joints_made == 0);

    /* In the same cells it does not move there again. A layer has a quarter of the sphere, the rows
     * are kept as they are, and its joints are asked for. */
    GREF(uint32_t, moby + 0xA4u) = 0x0C060C06u;
    GREF(gaddr, moby + 0x50u) = layer;
    GREF(gaddr, layer) = over;
    GREF(float, layer + 0x18u) = 0.25f;
    set(over, 0, 0, 0, 0);
    GREF(uint16_t, moby + 0x34u) = 0x100;
    set(moby + 0xF0u, 0, 0, 0, 0);
    GREF(uint8_t, moby + 0x55u) = 0x20;
    func_004706F0(moby);
    CHECK(is(moby + 0xC0u, 0, 1, 0, 0) && is(moby, 102400, 206336, 5888, 3072));
    CHECK(cell_moves == 1 && joints_made == 1 && GREF(int16_t, moby + 0x94u) == 2);

    /* The other hand's has y the other way; one that is gone is left as it is. */
    GREF(uint16_t, moby + 0x34u) = 0x8000;
    func_004706F0(moby);
    CHECK(is(moby + 0xC0u, 1, 0, 0, 0) && is(moby + 0xD0u, 0, -1, 0, 0));
    GREF(int8_t, moby + 0x20u) = -1;
    func_004706F0(moby);
    CHECK(GREF(int16_t, moby + 0x94u) == 3);
}

int main(void) {
    /* The console's memory and its scratchpad, at their own addresses from one base. */
    openrac_guest_base = calloc(1, 0x70004000u);
    CHECK(openrac_guest_base != NULL);
    test_decode();
    test_decode_over();
    test_chain();
    test_skin();
    test_place();
    free(openrac_guest_base);
    return 0;
}
