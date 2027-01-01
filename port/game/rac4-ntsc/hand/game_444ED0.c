/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's segment through the triangles collected near a sphere, in C: hand-written VU0 assembly in the
 * decompilation (ASM_FUNC in src/game/00444ED0.c). Up Your Arsenal's func_L01_003FE378 (hand/levels_3FDCA0.c), but
 * the face's kind is kept, not the triangle's address. In tables/ps2_float.tsv. */
#include "common.h"

extern u8 *D_00221348; /* the collected triangles */
extern u8 D_00239740[]; /* the last hit */

/* The disc stores what earlier VU0 code left in the w lanes of $vf25 to $vf29 in the results' w fields. Nothing
 * reads them; the C keeps five words for them. */
static f32 *lanes_w(void) {
    static f32 w[5];

    return w;
}

typedef struct {
    f32 x, y, z, w;
} __attribute__((aligned(16))) Vec;

typedef union {
    f32 f;
    s32 i;
} Bits;

/* A collected triangle: corners and normal; w of a holds the face's kind, w of b the moby, w of n the normal's squared
 * length. */
typedef struct {
    Vec a, b, c, n;
} Triangle;

/* The bits of a float as a signed word (the routines test signs this way). */
static s32 bits(f32 f) {
    Bits b;

    b.f = f;
    return b.i;
}

/* VU0's square root (of the magnitude). */
static f32 root(f32 x) {
    return __builtin_sqrtf(__builtin_fabsf(x));
}

/* VU0's reciprocal square root: a / sqrt|x|. */
static f32 over_root(f32 a, f32 x) {
    return a / root(x);
}

/* Component-wise a - b (w is left zero). */
static Vec vsub(Vec a, Vec b) {
    Vec r;

    r.x = a.x - b.x;
    r.y = a.y - b.y;
    r.z = a.z - b.z;
    r.w = 0.0f;
    return r;
}

/* Component-wise a + b (w is left zero). */
static Vec vadd(Vec a, Vec b) {
    Vec r;

    r.x = a.x + b.x;
    r.y = a.y + b.y;
    r.z = a.z + b.z;
    r.w = 0.0f;
    return r;
}

/* Component-wise a * b (w is left zero). */
static Vec vmul(Vec a, Vec b) {
    Vec r;

    r.x = a.x * b.x;
    r.y = a.y * b.y;
    r.z = a.z * b.z;
    r.w = 0.0f;
    return r;
}

/* a scaled by s (w is left zero). */
static Vec vscale(Vec a, f32 s) {
    Vec r;

    r.x = a.x * s;
    r.y = a.y * s;
    r.z = a.z * s;
    r.w = 0.0f;
    return r;
}

/* a + b * s. */
static Vec vmadd(Vec a, Vec b, f32 s) {
    return vadd(a, vscale(b, s));
}

/* The cross product a x b. */
static Vec vcross(Vec a, Vec b) {
    Vec r;

    r.x = a.y * b.z - b.y * a.z;
    r.y = a.z * b.x - b.z * a.x;
    r.z = a.x * b.y - b.x * a.y;
    r.w = 0.0f;
    return r;
}

/* The dot product, x + y first. */
static f32 dot(Vec a, Vec b) {
    Vec p = vmul(a, b);
    f32 sum = p.x + p.y;

    return sum + 1.0f * p.z;
}

/* The nearest crossing so far of a segment through triangles, from the front: how far along it is, the point, the
 * triangle's normal and its corners. */
typedef struct {
    f32 t;
    Vec hit, n, a, b, c;
} Cross;

/* Tests the segment from..to (dir = to - from) against the triangle v0, v0 + e1, v0 + e2 with the normal n: 1 when it
 * goes through from the front, nearer than the crossing before. */
static s32 cross_triangle(Cross *best, Vec from, Vec to, Vec dir, Vec v0, Vec e1, Vec e2, Vec n) {
    Vec zero = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec hit;
    f32 before = dot(vsub(v0, from), n);
    f32 after = dot(vsub(v0, to), n);
    f32 t = before / dot(dir, n);

    if (bits(before) >= 0 || bits(after) <= 0) {
        return 0;
    }
    hit = vmadd(vscale(vsub(from, v0), 1.0f), dir, t);
    if (bits(dot(vcross(hit, e1), n)) < 0 || bits(dot(vcross(e2, hit), n)) < 0 ||
        bits(dot(vcross(vsub(hit, e1), vsub(e2, e1)), n)) < 0 || bits(best->t - t) <= 0) {
        return 0;
    }

    best->t = 0.0f + t;
    best->hit = vadd(hit, v0);
    best->n = vadd(n, zero);
    best->a = vadd(zero, v0);
    best->b = vadd(e1, v0);
    best->c = vadd(e2, v0);
    return 1;
}

/* Writes a crossing to the collision globals: which moby and which kind of face. */
static void keep(Cross *best, u32 moby, u32 kind) {
    Vec *g = (Vec *)D_00239740;
    f32 *w = lanes_w();

    best->hit.w = w[0];
    best->n.w = w[1];
    best->a.w = w[2];
    best->b.w = w[3];
    best->c.w = w[4];
    g[2] = best->hit;
    g[4] = best->n;
    g[5] = best->a;
    g[6] = best->b;
    g[7] = best->c;
    *(u32 *)(D_00239740 + 0x18) = moby;
    *(u32 *)(D_00239740 + 0x1C) = kind;
}

/* The first of `count` collected triangles, each moved out along its normal by `radius`, that the segment from..to goes
 * through from the front: 1 with the hit in the collision globals, else 0. */
s32 func_00444ED0(Vec *from, Vec *to, f32 radius, s32 count) {
    Vec zero = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec a = *from, b = *to, dir = vsub(b, a);
    Triangle *triangle = (Triangle *)D_00221348;
    u32 moby = 0, kind = 0;
    Cross best;

    best.t = 0.0f + 1.0f;
    for (; count != 0; count--, triangle++) {
        Vec n = triangle->n;
        f32 out = over_root(radius, n.w);

        if (bits(dot(dir, n)) >= 0 || bits(n.w) == 0) {
            continue;
        }
        if (cross_triangle(&best, a, b, dir, vmadd(vadd(triangle->a, zero), n, out), vsub(triangle->b, triangle->a),
                           vsub(triangle->c, triangle->a), n)) {
            moby = *(u32 *)&triangle->b.w;
            kind = *(u32 *)&triangle->a.w;
        }
    }

    if (kind == 0) {
        return 0;
    }
    keep(&best, moby, kind);
    return 1;
}
