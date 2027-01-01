/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's segment through the mesh groups of a list, in C: hand-written VU0 assembly in the decompilation
 * (ASM_FUNC in src/overlays/shared/L00_005A7B18.c). The list is that of Up Your Arsenal's sphere against mesh groups
 * (rac3-pal's hand/levels_3FDCA0.c), lengths are in 64ths of a unit. In tables/ps2_float.tsv. */
#include "common.h"

extern u8 *D_L00_00222320; /* the list of groups: their number, and from +0x10 the groups */
extern u8 D_L00_0023EB40[]; /* the last hit */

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

/* A mesh group: the centre and radius of its sphere, its faces and its vertices. The faces, four bytes each, stand
 * behind the vertices, four halfwords each. */
typedef struct {
    u16 centre[3];
    u16 radius;
    u8 faces;
    u8 pad9;
    u16 vertices;
    u16 *data;
} Group;

/* A vertex in the scratchpad: its place and the sides of the segment's box it lies outside. */
typedef struct {
    f32 x, y, z;
    u32 outside;
} __attribute__((aligned(16))) Vertex;

#define CANDIDATES ((u32 *)0x70000000)
#define VERTICES ((Vertex *)0x70002000)

/* The bits of a float as a signed word (the routines test signs this way). */
static s32 bits(f32 f) {
    Bits b;

    b.f = f;
    return b.i;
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
 * goes through from the front, nearer than the crossing before and past the start. */
static s32 cross_triangle(Cross *best, Vec from, Vec to, Vec dir, Vec v0, Vec e1, Vec e2, Vec n) {
    Vec zero = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec hit;
    f32 before = dot(vsub(v0, from), n);
    f32 after = dot(vsub(v0, to), n);
    f32 t = before / dot(dir, n);

    if (bits(before) >= 0 || bits(after) <= 0 || bits(t) <= 0) {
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
    Vec *g = (Vec *)D_L00_0023EB40;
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
    *(u32 *)(D_L00_0023EB40 + 0x18) = moby;
    *(u32 *)(D_L00_0023EB40 + 0x1C) = kind;
}

/* Lists the groups whose sphere's box meets the segment's; returns how many. */
static s32 near_groups(const u16 *low, const u16 *high) {
    s32 left = *(s32 *)D_L00_00222320;
    Group *group = (Group *)(D_L00_00222320 + 0x10);
    s32 found = 0;

    for (; left > 0; left--, group++) {
        s32 i;

        for (i = 0; i < 3; i++) {
            s32 first = group->centre[i] - group->radius;
            s32 last = group->centre[i] + group->radius;

            if (first < 0) {
                first = 0;
            }
            if (last > 0xFFFF) {
                last = 0xFFFF;
            }
            if (first > high[i] || last < low[i]) {
                break;
            }
        }
        if (i == 3) {
            CANDIDATES[found++] = (u32)group;
        }
    }

    return found & 0x3FF;
}

/* Puts a group's vertices in the scratchpad, two at a time, each with the sides of the box it lies outside. */
static void load_vertices(const Group *group, const u16 *low, const u16 *high) {
    u16 *from = group->data;
    Vertex *to = VERTICES;
    s32 left;

    for (left = group->vertices; left > 0 || to == VERTICES; left -= 2) {
        s32 k;

        for (k = 0; k < 2; k++, from += 4, to++) {
            u32 outside = 0;
            s32 i;

            for (i = 0; i < 3; i++) {
                if ((s16)(from[i] - low[i]) < 0) {
                    outside |= 1 << (8 * i);
                }
                if ((s16)(high[i] - from[i]) < 0) {
                    outside |= 2 << (8 * i);
                }
            }
            to->x = (f32)(s32)from[0];
            to->y = (f32)(s32)from[1];
            to->z = (f32)(s32)from[2];
            to->outside = outside;
        }
    }
}

static u16 cell(f32 x) {
    return (u16)(s32)x;
}

/* The first triangle of the list's groups that the segment from..to goes through from the front: 1 with the hit in the
 * collision globals, else 0. */
s32 func_L00_005A7B18(Vec *from, Vec *to) {
    f32 unit = 1.0f / 64.0f;
    Vec a, b, dir;
    u16 low[3], high[3];
    Cross best;
    s32 count, i;
    s32 hit = 0;

    if (D_L00_00222320 == 0) {
        return 0;
    }

    a = vscale(*from, 64.0f);
    b = vscale(*to, 64.0f);
    dir = vsub(b, a);
    low[0] = cell(a.x < b.x ? a.x : b.x);
    low[1] = cell(a.y < b.y ? a.y : b.y);
    low[2] = cell(a.z < b.z ? a.z : b.z);
    high[0] = cell(a.x > b.x ? a.x : b.x);
    high[1] = cell(a.y > b.y ? a.y : b.y);
    high[2] = cell(a.z > b.z ? a.z : b.z);
    best.t = 0.0f + 1.0f;
    count = near_groups(low, high);

    for (i = 0; i < count; i++) {
        Group *group = (Group *)CANDIDATES[i];
        u8 *face = (u8 *)(group->data + group->vertices * 4);
        s32 left;

        load_vertices(group, low, high);
        for (left = group->faces; left != 0; left--, face += 4) {
            Vertex *v0 = &VERTICES[face[0]];
            Vertex *v1 = &VERTICES[face[1]];
            Vertex *v2 = &VERTICES[face[2]];
            Vec corner, e1, e2;

            if ((v0->outside & v1->outside & v2->outside) != 0) {
                continue; /* all three past one side of the box */
            }
            corner = *(Vec *)v0;
            e1 = vsub(*(Vec *)v1, corner);
            e2 = vsub(*(Vec *)v2, corner);
            hit |= cross_triangle(&best, a, b, dir, corner, e1, e2, vcross(e2, e1));
        }
    }

    if (!hit) {
        return 0;
    }
    best.hit = vscale(best.hit, unit);
    best.a = vscale(best.a, unit);
    best.b = vscale(best.b, unit);
    best.c = vscale(best.c, unit);
    keep(&best, 0, 0);
    return 1;
}
