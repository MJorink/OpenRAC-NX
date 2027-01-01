/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A shadow volume's points on its plane, in C (hand-written VU0 assembly in the original). In
 * tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

typedef union {
    vu0_q q;
    vu0_f4 v;
} Quad;

extern vu0_f4 D_00221BA0; /* from the points to their copies; w a half */
extern vu0_f4 D_00221BB0; /* the light's direction */

#define POINTS ((vu0_f4 *)0x70000000)

/* A float's order among floats, as VU0's max and min have it: by its bits, sign and magnitude. */
static s32 order(f32 f) {
    union {
        f32 f;
        s32 i;
    } u;

    u.f = f;
    return u.i < 0 ? u.i ^ 0x7FFFFFFF : u.i;
}

static f32 low(f32 a, f32 b) {
    return order(a) < order(b) ? a : b;
}

static f32 high(f32 a, f32 b) {
    return order(a) > order(b) ? a : b;
}

/* p moved along the light onto the plane, one component: `part` is the light's component times the plane's
 * x, y, z and w. */
static f32 onto(f32 p, f32 light, vu0_f4 plane, vu0_f4 at) {
    f32 r = p - light * plane.w;

    r = r - (light * plane.x) * at.x;
    r = r - (light * plane.y) * at.y;
    return r - (light * plane.z) * at.z;
}

/* Moves `count` points, each 32 bytes from the last, along the light onto the plane (normal, distance), and
 * returns the sphere around them and their copies at D_00221BA0 from them: centre, radius. */
vu0_q func_004DDA50(u8 *plane_at, s32 count) {
    vu0_f4 plane = *(vu0_f4 *)((u32)plane_at & ~15u);
    vu0_f4 light = D_00221BB0;
    vu0_f4 away = D_00221BA0;
    vu0_f4 *at = POINTS;
    vu0_f4 lo, hi, size;
    f32 far = 1.5845632502852868e29f;
    Quad sphere;

    lo.x = lo.y = lo.z = far;
    hi.x = hi.y = hi.z = 0.0f - far;
    do {
        vu0_f4 p = *at, r;

        r.x = onto(p.x, light.x, plane, p);
        r.y = onto(p.y, light.y, plane, p);
        r.z = onto(p.z, light.z, plane, p);
        r.w = 0.0f; /* what VU0 held; nobody reads it */
        *at = r;
        at += 2;
        lo.x = low(lo.x, r.x);
        lo.y = low(lo.y, r.y);
        lo.z = low(lo.z, r.z);
        hi.x = high(hi.x, r.x);
        hi.y = high(hi.y, r.y);
        hi.z = high(hi.z, r.z);
    } while (--count != 0);

    size.x = (hi.x - lo.x) + fabs_asm(away.x) * 1.0f;
    size.y = (hi.y - lo.y) + fabs_asm(away.y) * 1.0f;
    size.z = (hi.z - lo.z) + fabs_asm(away.z) * 1.0f;
    size.x = size.x * size.x;
    size.y = size.y * size.y;
    size.z = size.z * size.z;
    size.x = size.x + size.y;
    size.x = size.x + size.z;
    sphere.v.x = lo.x * away.w + hi.x * away.w + away.x * away.w;
    sphere.v.y = lo.y * away.w + hi.y * away.w + away.y * away.w;
    sphere.v.z = lo.z * away.w + hi.z * away.w + away.z * away.w;
    sphere.v.w = away.w * sqrt_asm(size.x);
    return sphere.q;
}
