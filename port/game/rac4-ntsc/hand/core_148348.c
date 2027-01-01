/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's array of random numbers, in C: hand-written VU0 assembly in the decompilation (ASM_FUNC in
 * src/core/00148348.c), which runs on the vector unit's random register. In tables/ps2_float.tsv. */
#include "common.h"

typedef struct {
    f32 v[4];
} Lanes;

/* The random register's 23 bits, stirred by a float's and moved on by one: they become the fraction of the next
 * number, from 1 to 2. */
static f32 next(u32 *state, f32 stir) {
    union {
        f32 f;
        u32 u;
    } bits;

    bits.f = stir;
    *state = (*state ^ bits.u) & 0x7FFFFF;
    *state = ((*state << 1) | (((*state >> 4) ^ (*state >> 22)) & 1)) & 0x7FFFFF;
    bits.u = 0x3F800000 | *state;
    return bits.f;
}

static u32 state_of(f32 seed) {
    union {
        f32 f;
        u32 u;
    } bits;

    bits.f = seed;
    return bits.u & 0x7FFFFF;
}

/* The next lane comes first. */
static void turn(Lanes *seed) {
    f32 first = seed->v[0];

    seed->v[0] = seed->v[1];
    seed->v[1] = seed->v[2];
    seed->v[2] = seed->v[3];
    seed->v[3] = first;
}

/* Fills [to, end) with random numbers from 0 to scale. The four seeds, numbers from 1 to 2, are kept for the next
 * call. Up to the first quadword boundary and after the last one it goes number by number, between them by four. */
void func_00148348(f32 *to, f32 *end, void *seeds, f32 scale) {
    Lanes seed = *(Lanes *)((u32)seeds & ~15u);
    f32 *first = (f32 *)(((u32)to + 15) & ~15u);
    f32 *last = (f32 *)((u32)end & ~15u);
    f32 base = 0.0f - scale;
    u32 state;
    s32 i;

    if ((s32)((u32)last - (u32)first) > 0) {
        state = state_of(seed.v[3]);
        while (to != first) {
            f32 value = base + seed.v[0] * scale;

            seed.v[0] = next(&state, seed.v[0]);
            turn(&seed);
            *to++ = value;
        }
        do {
            Lanes value;

            for (i = 0; i < 4; i++) {
                value.v[i] = base + seed.v[i] * scale;
            }
            for (i = 0; i < 4; i++) {
                seed.v[i] = next(&state, seed.v[i]);
            }
            *(Lanes *)to = value;
            to += 4;
        } while (to != last);
    }

    if ((s32)((u32)end - (u32)to) > 0) {
        state = state_of(seed.v[3]);
        do {
            seed.v[0] = next(&state, seed.v[0]);
            *to++ = base + seed.v[0] * scale;
            turn(&seed);
        } while (to != end);
    }

    *(Lanes *)((u32)seeds & ~15u) = seed;
}
