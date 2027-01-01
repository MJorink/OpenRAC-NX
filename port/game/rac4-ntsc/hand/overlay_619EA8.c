/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's swirling particle, in C: the decompilation's C turns the particle in inline VU0 assembly
 * (src/overlays/shared/L00_00619EA8.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

/* What a swirling particle keeps: lengths are in 1/128, the two colours have four bits a channel. */
typedef struct {
    u16 first_color;
    u16 last_color;
    s8 turns;
    u8 angle;
    u8 first_radius;
    u8 last_radius;
    s16 way[3];
    u16 first_size;
    s16 place[3];
    u16 last_size;
    s16 side[3];
    u16 life; /* ten bits, and six for how much its own angle turns a frame */
} SwirlWords;

typedef struct {
    u8 pad0[4];
    s32 color;
    u8 angle;
    u8 pad9;
    s16 age;
    f32 size;
    f32 position[4];
    SwirlWords swirl;
} SwirlParticle;

typedef union {
    f32 f;
    u32 word;
} Bits;

extern f32 func_00453BA0(f32);           /* an angle in -pi to pi */
extern s32 func_00453C68(s32, s32, f32); /* a colour between two */
extern s32 func_004756A8(s32, s32, f32); /* a number between two */
extern f32 func_004756D0(f32, f32, f32); /* the same for floats */
extern void func_00490AC8();             /* the particle is done; the decompilation's file has its own type for it */

/* A colour of four bits a channel as one of eight. */
static s32 wide_color(s32 color) {
    return (((s16)color >> 12) << 28) | (((s16)color >> 8 & 0xFF) << 20) | (((s16)color >> 4 & 0xFF) << 12) |
           ((color & 0xFF) << 4);
}

/* out = a x b + from * weight */
static void cross_add(f32 *out, const f32 *a, const f32 *b, const f32 *from, f32 weight) {
    out[0] = a[1] * b[2] + from[0] * weight - a[2] * b[1];
    out[1] = a[2] * b[0] + from[1] * weight - a[0] * b[2];
    out[2] = a[0] * b[1] + from[2] * weight - a[1] * b[0];
}

/* Turns v by a quaternion whose four numbers are given times the square root of two. */
static void turn_vector(f32 *v, const f32 *turn) {
    f32 t[3], out[3];
    s32 i;

    cross_add(t, turn, v, v, -turn[3]);
    cross_add(out, turn, t, v, 1.0f);
    for (i = 0; i < 3; i++) {
        v[i] = out[i];
    }
}

/* Moves a particle along its way and around it: the angle and the distance from the way run from their first to their
 * last value over its life, as its colour and its size do. */
void func_L00_00619EA8(SwirlParticle *p) {
    SwirlWords *s = &p->swirl;
    s32 life = s->life & 0x3FF;
    f32 way[3], side[3], turn[4], half[2];
    f32 t, step, stretch, radius, first, angle;
    Bits square;
    s32 vf15;
    s32 spin, i;

    p->age++;
    if (p->age >= life) {
        func_00490AC8(p);
        return;
    }

    t = (f32)p->age / (f32)life;
    for (i = 0; i < 3; i++) {
        way[i] = (f32)s->way[i] * 0.0078125f;
    }
    square.f = way[0] * way[0] + way[1] * way[1] + way[2] * way[2];
    step = __builtin_sqrtf(square.f) / (f32)life;
    stretch = square.word != 0 ? step / __builtin_sqrtf(square.f) : 0.0f;
    for (i = 0; i < 3; i++) {
        p->position[i] = (f32)s->place[i] * 0.0078125f + way[i] * stretch;
        s->place[i] = (s32)(p->position[i] * 128.0f);
    }

    radius = func_004756D0(s->first_radius * 0.0625f, s->last_radius * 0.0625f, t);
    first = (f32)s->angle * 1.40625f * 0.017453292f;
    angle = func_00453BA0(func_004756D0(-3.1415927f, 3.1415927f, (f32)s->turns * 0.0625f * t) + first);
    vu0_sin_cos(angle * 0.5f, half, vf15);
    stretch = square.word != 0 ? 1.0f / __builtin_sqrtf(square.f) : 0.0f;
    for (i = 0; i < 3; i++) {
        side[i] = radius * ((f32)s->side[i] * 0.0078125f);
        turn[i] = way[i] * stretch * half[0] * 1.4142135f;
    }
    turn[3] = (0.0f - half[1]) * 1.4142135f;
    turn_vector(side, turn);
    for (i = 0; i < 3; i++) {
        p->position[i] += side[i];
    }

    p->color = func_00453C68(wide_color(s->first_color), wide_color(s->last_color), t);
    p->size = (f32)func_004756A8(s->first_size << 6, s->last_size << 6, t);
    spin = s->life >> 10;
    if (spin & 0x20) {
        spin = -(spin ^ 0x20);
    }
    p->angle += spin;
}
