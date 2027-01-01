/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's collision against objects and collision pieces (src/game/00443A38.c, hand-written EE and VU0
 * assembly), in C. func_00443A38, "which objects touch this sphere", is Up Your Arsenal's func_003D4D00
 * (rac3-pal/hand/frontbin_3D4D00.c) but for the joints, which each object has as matrices of its own here, and
 * for four of the flags; func_00444710 and func_00444CA8, a sphere against a list of collision pieces, are its
 * func_L01_003FDCA0 and func_L01_003FE1D8 (levels_3FDCA0.c), and func_00444C98 is a segment against the same.
 *
 * The world's 64 x 64 grid of 16-unit cells names the objects near the sphere. Each is tried once:
 * first its bounding sphere, then the triangles of its collision mesh (their corners moved by the
 * object's matrix into the scratchpad), then its list of spheres and capsules, some fixed to its joints.
 * The objects touched are listed, and those that take damage are given the caller's damage record.
 * Lengths inside are in 1024ths of a unit; those of the pieces in 64ths. */
#include "common.h"

typedef struct {
    f32 x, y, z, w;
} __attribute__((aligned(16))) Vec;

typedef struct {
    u64 lo, hi;
} Quad;

#define VEC(at) (*(Vec *)((u32)(at) & ~15u))
#define QUAD(at) (*(Quad *)((u32)(at) & ~15u))
#define D(at) (*(u64 *)((u32)(at) & ~7u))
#define W(at) (*(u32 *)((u32)(at) & ~3u))
#define H(at) (*(u16 *)((u32)(at) & ~1u))
#define B(at) (*(u8 *)(u32)(at))

#define QUERY 0x00239740          /* the query's shared state */
#define STAMP W(QUERY + 0x10)     /* this query's number; negative stops queries */
#define NEXT_RECORD W(QUERY + 0x14)
#define FIRST_HIT W(QUERY + 0x18)
#define HIT_PART W(QUERY + 0x1C)
#define HIT_OFFSET QUERY + 0x20
#define OBJECTS W(0x002213F4) /* the objects, 0x100 bytes each */
#define HITS 0x0023EC00                /* the objects touched, closed by a zero */
#define RECORDS 0x002397C0             /* 64 damage records of 0x40 bytes */
#define GRID 0x002480E0                /* a cell: u16 list's place / 32, u8 length */
#define GRID_LISTS (GRID + 0x4000)
#define RUNS 0x70003800                /* the cells' lists: start and end of each */
#define CORNERS 0x70002000
#define JOINT 0x40       /* the bytes of an object's joint, a matrix */
#define JOINT_PLACE 0x30 /* its last row */

static s32 negative(f32 value) {
    union {
        f32 f;
        u32 u;
    } bits;

    bits.f = value;
    return (bits.u >> 31) != 0;
}

static u32 float_bits(f32 value) {
    union {
        f32 f;
        u32 u;
    } bits;

    bits.f = value;
    return bits.u;
}

static f32 dot(Vec a, Vec b) {
    return a.x * b.x + a.y * b.y + 1.0f * (a.z * b.z);
}

static Vec difference(Vec a, Vec b) {
    a.x = a.x - b.x;
    a.y = a.y - b.y;
    a.z = a.z - b.z;
    return a;
}

/* rows * v, without a translation */
static Vec turned(const Vec *row, Vec v) {
    Vec out;

    out.x = row[0].x * v.x + row[1].x * v.y + row[2].x * v.z;
    out.y = row[0].y * v.x + row[1].y * v.y + row[2].y * v.z;
    out.z = row[0].z * v.x + row[1].z * v.y + row[2].z * v.z;
    out.w = v.w;
    return out;
}

/* rows * v + origin * k */
static Vec placed(const Vec *row, Vec origin, f32 k, Vec v) {
    Vec out = turned(row, v);

    out.x = out.x + origin.x * k;
    out.y = out.y + origin.y * k;
    out.z = out.z + origin.z * k;
    return out;
}

static Vec sized(Vec v, f32 by) {
    v.x = v.x * by;
    v.y = v.y * by;
    v.z = v.z * by;
    v.w = v.w * by;
    return v;
}

static Vec cross(Vec a, Vec b) {
    Vec out;

    out.x = a.y * b.z - b.y * a.z;
    out.y = a.z * b.x - b.z * a.x;
    out.z = a.x * b.y - b.x * a.y;
    out.w = 0.0f;
    return out;
}

/* How far along `axis` the point at `rel` is, from 0 to 1. */
static f32 along_segment(Vec rel, Vec axis) {
    f32 t = dot(rel, axis) / dot(axis, axis);

    if (negative(t)) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    return t;
}

/* Lists the grid cells under the box in the scratchpad. */
static void list_cells(u32 x0, u32 y0, u32 x1, u32 y1) {
    u32 to = RUNS;
    u32 x, y;

    y = y0;
    do {
        x = x0;
        do {
            u32 cell = GRID + x * 4 + (y << 8);
            u32 start = GRID_LISTS + H(cell) * 32;

            W(to) = start;
            W(to + 4) = start + B(cell + 2) * 2;
            to += 8;
        } while (x++ != x1);
    } while (y++ != y1);
    D(to) = 0;
}

/* The corners of the mesh, turned and sized, each with the sides of the query's box it is beyond:
 * a byte for each axis, 1 below and 2 above. */
static void place_corners(u32 from, s32 bytes, const Vec *row, Vec low, Vec high) {
    u32 to = CORNERS;
    s32 i, k;

    do {
        for (i = 0; i < 2; i++) {
            u32 at = from + i * 8;
            Vec v;
            u32 code = 0;

            v.x = (f32)(s16)H(at);
            v.y = (f32)(s16)H(at + 2);
            v.z = (f32)(s16)H(at + 4);
            v.w = 0.0f;
            v = turned(row, v);
            for (k = 0; k < 3; k++) {
                u32 below = float_bits((&v.x)[k] - (&low.x)[k]) >> 31;
                u32 above = float_bits((&high.x)[k] - (&v.x)[k]) >> 31;

                code |= (below | above << 1) << (k * 8);
            }
            VEC(to + i * 16) = v;
            W(to + i * 16 + 0xC) = code;
        }
        from += 0x10;
        to += 0x20;
        bytes -= 0x10;
    } while (bytes > 0);
}

/* Whether the sphere at `point` (relative to the object) touches the triangle of the face word
 * `face`, one of its three corner indices a byte and its flags above them. */
static s32 touches_face(u32 face, u32 flags, Vec point, f32 reach) {
    u32 a = CORNERS + (face & 0xFF) * 16;
    u32 b = CORNERS + (face >> 8 & 0xFF) * 16;
    u32 c = CORNERS + (face >> 16 & 0xFF) * 16;
    u32 kind = face >> 24;
    Vec origin, e1, e2, d, n, on, from, edge, near, first, second, third, off;
    f32 height, q, t;

    if ((s32)(W(a + 0xC) & W(b + 0xC) & W(c + 0xC)) > 0) {
        return 0;
    }
    if (((flags ^ 0x10) & 0x90 & kind) != 0) {
        return 0;
    }
    origin = VEC(a);
    e1 = difference(VEC(b), origin);
    e2 = difference(VEC(c), origin);
    d = difference(point, origin);
    n = cross(e2, e1);
    if ((flags & 0x20) != 0 && (((flags >> 8) ^ kind) & 0xF) == 0) {
        return 0;
    }
    height = dot(d, n);
    q = height / dot(n, n);
    if ((flags & 0x1000) == 0 && negative(height)) {
        return 0;
    }
    off.x = n.x * q;
    off.y = n.y * q;
    off.z = n.z * q;
    on.x = d.x + (0.0f - n.x) * q;
    on.y = d.y + (0.0f - n.y) * q;
    on.z = d.z + (0.0f - n.z) * q;
    first = cross(on, e1);
    second = cross(e2, on);
    third = cross(difference(on, e1), difference(e2, e1));
    if (negative(reach - dot(off, off))) {
        return 0;
    }
    first.x = first.x * n.x;
    second.x = second.x * n.x;
    third.x = third.x * n.x;

    from.x = from.y = from.z = 0.0f;
    if (negative(first.y * n.y + first.x + 1.0f * (first.z * n.z))) {
        edge = e1;
    } else if (negative(second.y * n.y + second.x + 1.0f * (second.z * n.z))) {
        from = e2;
        edge.x = edge.y = edge.z = 0.0f;
    } else if (negative(third.y * n.y + third.x + 1.0f * (third.z * n.z))) {
        from = e1;
        edge = e2;
    } else {
        return 1;
    }
    near = difference(on, from);
    edge = difference(edge, from);
    t = along_segment(near, edge);
    near.x = from.x + edge.x * t;
    near.y = from.y + edge.y * t;
    near.z = from.z + edge.z * t;
    off = difference(near, difference(point, origin));
    return !negative(reach - dot(off, off));
}

/* Whether the sphere touches the sphere or capsule `part`. */
static s32 touches_part(u32 part, u32 joints, const Vec *row, Vec origin, f32 scale, Vec point,
                        f32 radius, f32 reach) {
    Vec body, axis, rel, out;
    f32 wide, d, inverse, near;
    s32 type = (s8)B(part);

    if (type == 1) {
        body = placed(row, origin, 1.0f, sized(VEC(part + 0x10), scale));
    } else if (type == 2) {
        Vec offset = VEC(part + 0x10);

        body = VEC(joints + W(part + 4) * JOINT + JOINT_PLACE);
        body.w = VEC(part).w;
        body.x = body.x + offset.x;
        body.y = body.y + offset.y;
        body.z = body.z + offset.z;
        body = placed(row, origin, 1.0f, sized(body, scale));
    } else {
        if (type == 3) {
            f32 height;

            body = sized(VEC(part + 0x10), scale);
            height = VEC(part).y * scale;
            body = placed(row, origin, 1.0f, body);
            axis.x = row[2].x * height;
            axis.y = row[2].y * height;
            axis.z = row[2].z * height;
            wide = body.w;
        } else {
            Vec a = VEC(joints + (s16)H(part + 4) * JOINT + JOINT_PLACE);
            Vec b = VEC(joints + (s16)H(part + 6) * JOINT + JOINT_PLACE);

            wide = VEC(part).w * scale;
            a.x = a.x * scale;
            a.y = a.y * scale;
            a.z = a.z * scale;
            b.x = b.x * scale;
            b.y = b.y * scale;
            b.z = b.z * scale;
            body = placed(row, origin, 1.0f, a);
            axis = difference(placed(row, origin, 1.0f, b), body);
        }
        rel = difference(point, body);
        d = along_segment(rel, axis);
        body.x = body.x + axis.x * d;
        body.y = body.y + axis.y * d;
        body.z = body.z + axis.z * d;
        body.w = wide;
    }

    out = difference(body, point);
    wide = radius + body.w;
    d = dot(out, out);
    if (negative(wide * wide - d)) {
        return 0;
    }
    /* The point of the part's surface towards the sphere, or its centre. */
    d = __builtin_sqrtf(d);
    inverse = 1.0f / d;
    near = d < body.w ? d : body.w;
    rel = difference(point, body);
    body.x = body.x + rel.x * inverse * near;
    body.y = body.y + rel.y * inverse * near;
    body.z = body.z + rel.z * inverse * near;
    out = difference(body, point);
    return !negative(reach - dot(out, out));
}

/* The damage records of the objects listed that take damage. */
static void give_damage(u32 end, u32 damage) {
    u32 at = HITS;
    u32 next = NEXT_RECORD;
    Quad first = QUAD(damage), second = QUAD(damage + 0x10);
    u64 third = D(damage + 0x20);

    while (at != end) {
        u32 object = W(at);
        u32 record = RECORDS + (next << 6);
        u32 old = 0, flags;
        s32 held;

        at += 4;
        if ((H(object + 0x34) & 0x4000) == 0) {
            continue;
        }
        held = (s8)B(object + 0x2C);
        flags = W(damage + 0x14);
        if (held >= 0) {
            u32 had = RECORDS + (held << 6);

            if (W(had + 0x3C) == object) {
                s32 spare = (s32)W(had + 0x2C) - (s32)W(damage + 0x1C);

                old = W(had + 0x24);
                if (spare >= 0) {
                    W(had + 0x24) = old | W(damage + 0x14);
                    continue;
                }
            }
        }
        VEC(record).x = 0.0f;
        VEC(record).y = 0.0f;
        VEC(record).z = 0.0f;
        VEC(record).w = 1.0f;
        QUAD(record + 0x10) = first;
        QUAD(record + 0x20) = second;
        D(record + 0x30) = third;
        W(record + 0x24) = flags | old;
        W(record + 0x3C) = object;
        B(object + 0x2C) = (u8)next;
        next = (next + 1) & 0x3F;
    }
    NEXT_RECORD = next;
}

/* `flags`: 4 the other parts, 0x10 also the faces with kind bit 0x10, 0x20 leave out the faces of kind
 * `flags >> 8` (16 kinds), 0x80 leave out those with kind bit 0x80, 0x1000 both sides of a face. Returns how many objects the
 * sphere at `point` touches, leaving out `ignore`; `damage`, if any, is the record to give them. */
s32 func_00443A38(Vec *point, u32 flags, u32 ignore, u32 damage, f32 radius) {
    Vec centre = VEC(point), low, high;
    f32 reach, wide;
    u32 joints;
    u32 hits = HITS;
    u32 run, base;
    s32 stamp = (s32)STAMP;

    if (stamp < 0) {
        return 0;
    }
    low.x = centre.x - radius;
    low.y = centre.y - radius;
    low.z = centre.z - radius;
    high.x = centre.x + radius;
    high.y = centre.y + radius;
    high.z = centre.z + radius;
    stamp += 1;
    STAMP = stamp;
    if (negative(low.x) || negative(low.y) || negative(low.z)) {
        return 0;
    }
    if ((s32)float_bits(radius) <= 0) {
        return 0;
    }
    if (!negative(high.x - 1024.0f) || !negative(high.y - 1024.0f) || !negative(high.z - 1024.0f)) {
        return 0;
    }
    centre.x = centre.x * 1024.0f;
    centre.y = centre.y * 1024.0f;
    centre.z = centre.z * 1024.0f;
    wide = radius * 1024.0f;
    reach = wide * wide;

    base = OBJECTS;
    list_cells((u32)(s32)low.x >> 4, (u32)(s32)low.y >> 4, (u32)(s32)high.x >> 4, (u32)(s32)high.y >> 4);

    for (run = RUNS; W(run) != 0; run += 8) {
        u32 at;

        for (at = W(run); at != W(run + 4); at += 2) {
            u32 object = base + (H(at) << 8);
            Vec bound = VEC(object), away, origin, row[3], sized_row[3];
            u32 shape, part;
            s32 mask, hit = 0;
            u32 parts_mask, wanted;
            s32 tags;
            f32 sum, scale;

            if (object == ignore) {
                continue;
            }
            away = difference(bound, centre);
            sum = wide + bound.w;
            shape = W(object + 0x98);
            sum = away.x * away.x - sum * sum + away.y * away.y + 1.0f * (away.z * away.z);
            if ((s32)W(object + 0xA0) == stamp || shape == 0 || (s32)float_bits(sum) > 0) {
                continue;
            }
            W(object + 0xA0) = stamp;
            joints = W(object + 0x58);

            origin = VEC(object + 0x10);
            row[0] = VEC(object + 0xC0);
            row[1] = VEC(object + 0xD0);
            row[2] = VEC(object + 0xE0);
            {
                union {
                    u32 u;
                    f32 f;
                } bits;

                bits.u = W(object + 0x70);
                scale = bits.f;
            }
            mask = (s32)W(object + 0x9C);
            origin.x = origin.x * 1024.0f;
            origin.y = origin.y * 1024.0f;
            origin.z = origin.z * 1024.0f;

            if (W(shape + 0xC) != 0 && mask >= 0) {
                s32 bytes = (s32)W(shape + 0xC);
                u32 corners, face, end;
                Vec rel, from, to;
                s32 i;

                for (i = 0; i < 3; i++) {
                    sized_row[i].x = row[i].x * scale;
                    sized_row[i].y = row[i].y * scale;
                    sized_row[i].z = row[i].z * scale;
                }
                rel = difference(centre, origin);
                from.x = rel.x - wide;
                from.y = rel.y - wide;
                from.z = rel.z - wide;
                to.x = rel.x + wide;
                to.y = rel.y + wide;
                to.z = rel.z + wide;
                corners = shape + W(shape + 4) + 0x10;
                place_corners(corners, bytes, sized_row, from, to);
                face = corners + W(shape + 0xC);
                end = face + W(shape + 8);
                for (; face != end; face += 4) {
                    if (touches_face(W(face), flags, rel, reach)) {
                        hit = 1;
                        break;
                    }
                }
            }

            if (!hit && W(shape + 4) != 0) {
                parts_mask = (u32)mask;
                wanted = ((flags & 4) == 0) + 1;
                tags = 0;
                part = shape + 0x10;
                while (tags >= 0) {
                    u32 off = parts_mask & 1;
                    u32 now = part;

                    parts_mask >>= 1;
                    tags = (s16)H(now + 2);
                    part += 0x20;
                    if (off == 0 && (wanted & (u32)tags) != 0 &&
                        touches_part(now, joints, row, origin, scale, centre, wide, reach)) {
                        hit = 1;
                        break;
                    }
                }
            }

            if (hit) {
                W(hits) = object;
                hits += 4;
            }
        }
    }

    W(hits) = 0;
    FIRST_HIT = W(HITS);
    VEC(HIT_OFFSET).x = 0.0f;
    VEC(HIT_OFFSET).y = 0.0f;
    VEC(HIT_OFFSET).z = 0.0f;
    VEC(HIT_OFFSET).w = 1.0f;
    HIT_PART = 0x3F;
    if (damage != 0 && hits != HITS) {
        give_damage(hits, damage);
    }
    return (s32)((hits - HITS) >> 2);
}

/* Collision pieces. */

extern u8 *D_00221340; /* the mesh list of func_00444710 */
extern u8 *D_00221344; /* the mesh list of func_00444CA8 */
extern u8 D_00239740[];

/* The disc stores the caller's VU0 w lanes of vf25-vf29 in the results' w fields. The C keeps those
 * five words itself: the collision routines only write the lane of vf26. */
static f32 *vf_w(void) {
    static f32 w[5];

    return w;
}
#define VF_W(n) (vf_w()[(n) - 25])

/* A collected triangle: corners and normal; w of a holds TOUCHED, w of n the normal's
 * squared length. */
typedef struct {
    Vec a, b, c, n;
} Tri;

/* A mesh group, one entry of a list's table; its first four halfwords are its sphere. */
typedef struct {
    u8 pad0[8];
    u8 faces;
    u8 pad9;
    u16 verts;
    u8 *data;
} Group;

/* A transformed vertex in the scratchpad: position and the box sides it lies outside. */
typedef struct {
    f32 x, y, z;
    u32 out;
} __attribute__((aligned(16))) Vert;

typedef union {
    f32 f;
    s32 i;
} Bits;

#define CANDIDATES ((u32 *)0x70000000)
#define VERTS ((Vert *)0x70002000)
#define TOUCHED 0x100C /* what a touch of a piece is named, whatever the kind of its face */

/* The bits of a float as a signed word (the routines test signs this way). */
static s32 bits(f32 f) {
    Bits b;

    b.f = f;
    return b.i;
}

/* The float with the bits x. */
static f32 float_of(u32 x) {
    Bits b;

    b.i = x;
    return b.f;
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
static f32 vdot(Vec a, Vec b) {
    Vec p = vmul(a, b);
    f32 sum = p.x + p.y;

    return sum + 1.0f * p.z;
}

/* VU0's max: compares the words as sign and magnitude. */
static f32 vmax(f32 a, f32 b) {
    s32 x = bits(a), y = bits(b);

    if (x < 0) {
        x ^= 0x7FFFFFFF;
    }
    if (y < 0) {
        y ^= 0x7FFFFFFF;
    }
    return x > y ? a : b;
}

/* VU0's min. */
static f32 vmin(f32 a, f32 b) {
    s32 x = bits(a), y = bits(b);

    if (x < 0) {
        x ^= 0x7FFFFFFF;
    }
    if (y < 0) {
        y ^= 0x7FFFFFFF;
    }
    return x < y ? a : b;
}

/* |v| with the most negative word saturated. */
static s32 sat_abs(s32 v) {
    if (v == (s32)0x80000000) {
        return 0x7FFFFFFF;
    }
    return v < 0 ? -v : v;
}

/* The squared value of the low halfword of d >> 1. */
static u32 half_square(s32 d) {
    s32 h = (s16)(d >> 1);

    return (u32)(h * h);
}

/* Lists in the scratchpad the list's entries whose sphere touches the sphere p (in 1/64 units,
 * radius in -p[3]); returns how many. */
static s32 cull(u8 *list, const s32 *p) {
    s32 count = *(s32 *)list;
    u16 *h = (u16 *)(list + 0x10);
    s32 n = 0;

    while (count > 0) {
        s32 d[4];
        s32 i;

        for (i = 0; i < 4; i++) {
            d[i] = (s32)((u32)h[i] - (u32)p[i]);
        }
        h += 8;
        count--;
        if (sat_abs(d[3]) - sat_abs(d[0]) < 0 || sat_abs(d[3]) - sat_abs(d[1]) < 0 ||
            sat_abs(d[3]) - sat_abs(d[2]) < 0) {
            continue;
        }
        CANDIDATES[n & 0x3FF] = (u32)(h - 8);
        if ((s32)(half_square(d[3]) - half_square(d[0]) - half_square(d[1]) - half_square(d[2])) >= 0) {
            n++;
        }
    }
    return n & 0x3FF;
}

/* Moves a group's vertices into the scratchpad and marks the box sides each lies outside; returns
 * the last vertex's fourth halfword. */
static u32 load_verts(const Group *g, const u16 *lo, const u16 *hi) {
    u16 *src = (u16 *)g->data;
    Vert *dst = VERTS;
    s32 left = g->verts;
    u32 last = 0;

    do {
        u16 v[8];
        s32 i, k;

        for (i = 0; i < 8; i++) {
            v[i] = src[i];
        }
        for (k = 0; k < 2; k++) {
            u16 *q = v + 4 * k;
            u32 out = 0;

            for (i = 0; i < 3; i++) {
                if ((s16)(q[i] - lo[i]) < 0) {
                    out |= 1 << (8 * i);
                }
                if ((s16)(hi[i] - q[i]) < 0) {
                    out |= 2 << (8 * i);
                }
            }
            dst[k].x = (f32)(s32)q[0];
            dst[k].y = (f32)(s32)q[1];
            dst[k].z = (f32)(s32)q[2];
            dst[k].out = out;
        }
        last = v[7];
        src += 8;
        dst += 2;
        left -= 2;
    } while (left > 0);
    return last;
}

/* The sphere (pos, radius) against a list: with `out`, writes the touched triangles downwards from
 * it and returns their count; without, keeps the nearest in the collision globals and returns 1. */
static s32 collide(f32 *pos, u8 *out, f32 radius, u8 *list) {
    Vec center, lo, hi, v0, e1, e2, rel, n, hit;
    Vec best_hit, best_n, best_a, best_b, best_c;
    s32 p[4];
    u16 lo16[3], hi16[3];
    f32 r64, near_w, best2, last_w;
    u8 *o = out;
    s32 found = 0;
    u32 *cand, *end;
    Vec one64;

    if (list == 0) {
        return 0;
    }
    r64 = radius * 64.0f;
    center.x = pos[0] * 64.0f;
    center.y = pos[1] * 64.0f;
    center.z = pos[2] * 64.0f;
    center.w = (0.0f - 1.0f * radius) * 64.0f;
    lo.x = center.x - r64;
    lo.y = center.y - r64;
    lo.z = center.z - r64;
    hi.x = center.x + r64;
    hi.y = center.y + r64;
    hi.z = center.z + r64;
    near_w = 1.0f * float_of(0x3F7FDF3Bu);
    best2 = r64 * r64;
    p[0] = (s32)center.x;
    p[1] = (s32)center.y;
    p[2] = (s32)center.z;
    p[3] = (s32)center.w;
    end = CANDIDATES + cull(list, p);
    best_hit = best_n = best_a = best_b = best_c = center;
    last_w = 0.0f;

    for (cand = CANDIDATES; cand != end; cand++) {
        Group *g = (Group *)*cand;
        u8 *face, *face_end;
        u32 word;

        lo16[0] = (u16)(s32)lo.x;
        lo16[1] = (u16)(s32)lo.y;
        lo16[2] = (u16)(s32)lo.z;
        hi16[0] = (u16)(s32)hi.x;
        hi16[1] = (u16)(s32)hi.y;
        hi16[2] = (u16)(s32)hi.z;
        last_w = float_of(load_verts(g, lo16, hi16));
        face = g->data + g->verts * 8;
        face_end = face + g->faces * 4;
        word = *(u32 *)face;
        while (face != face_end) {
            Vert *a = &VERTS[word & 0xFF];
            Vert *b = &VERTS[(word >> 8) & 0xFF];
            Vert *c = &VERTS[(word >> 16) & 0xFF];
            Vec ab, to_hit, edge, from, d;
            f32 q, plane, dist2, t;

            face += 4;
            word = *(u32 *)face;
            if ((s32)(a->out & b->out & c->out) > 0) {
                continue;
            }
            v0 = *(Vec *)a;
            e1 = vsub(*(Vec *)b, v0);
            e2 = vsub(*(Vec *)c, v0);
            last_w = float_of(b->out);
            rel = vsub(center, v0);
            n = vcross(e2, e1);
            plane = vdot(rel, n);
            q = plane / vdot(n, n);
            if (bits(plane) < 0) {
                continue;
            }
            d.x = 0.0f - n.x;
            d.y = 0.0f - n.y;
            d.z = 0.0f - n.z;
            d.w = 0.0f;
            {
                Vec zero = {0.0f, 0.0f, 0.0f, 0.0f};

                hit = vmadd(vadd(rel, zero), d, q);
                to_hit = vscale(n, q);
                dist2 = vdot(to_hit, to_hit);
                ab = vsub(e2, e1);
                edge = vsub(hit, e1);
                from = vcross(e2, hit);
                edge = vcross(edge, ab);
                to_hit = vcross(hit, e1);
                if (bits(best2 - dist2) < 0) {
                    continue;
                }
                to_hit = vmul(to_hit, n);
                from = vmul(from, n);
                edge = vmul(edge, n);
                {
                    f32 s0 = to_hit.y + to_hit.x;
                    f32 s1 = from.y + from.x;
                    f32 s2 = edge.y + edge.x;
                    Vec start, along;

                    s0 = s0 + 1.0f * to_hit.z;
                    s1 = s1 + 1.0f * from.z;
                    s2 = s2 + 1.0f * edge.z;
                    if (bits(s0) >= 0 && bits(s1) >= 0 && bits(s2) >= 0) {
                        goto accept;
                    }
                    if (bits(s0) < 0) {
                        start = vadd(zero, zero);
                        along = vadd(e1, zero);
                    } else if (bits(s1) < 0) {
                        start = vadd(e2, zero);
                        along = vadd(zero, zero);
                    } else {
                        start = vadd(e1, zero);
                        along = vadd(e2, zero);
                    }
                    along = vsub(along, start);
                    t = vdot(vsub(hit, start), along) / vdot(along, along);
                    t = vmin(vmax(0.0f + t, 0.0f), 1.0f);
                    hit = vmadd(vadd(start, zero), along, t);
                    {
                        Vec gap = vsub(center, v0);

                        gap = vsub(hit, gap);
                        dist2 = vdot(gap, gap);
                        if (bits(best2 - dist2) < 0) {
                            continue;
                        }
                    }
                }
            }
        accept:
            found = TOUCHED;
            best2 = dist2 * near_w;
            best_n = vadd(n, (Vec){0.0f, 0.0f, 0.0f, 0.0f});
            best_hit = vadd(hit, v0);
            best_a = vadd((Vec){0.0f, 0.0f, 0.0f, 0.0f}, v0);
            best_b = vadd(e1, v0);
            best_c = vadd(e2, v0);
            if (out != 0) {
                Vec sq, va, vb, vc, vn;
                f32 len2;

                sq = vmul(best_n, best_n);
                best2 = r64 * r64;
                if (o == out - 0x1000) {
                    continue;
                }
                len2 = sq.x + sq.y;
                o -= 0x40;
                len2 = len2 + 1.0f * sq.z;
                va = vscale(best_a, float_of(0x3C800000u));
                vb = vscale(best_b, float_of(0x3C800000u));
                vc = vscale(best_c, float_of(0x3C800000u));
                vn = best_n;
                VF_W(26) = 1.0f * len2;
                vn.w = VF_W(26);
                vc.w = float_of(c->out);
                ((Tri *)o)->a = va;
                ((Tri *)o)->b = vb;
                ((Tri *)o)->c = vc;
                ((Tri *)o)->n = vn;
                *(u32 *)(o + 0xC) = found;
                *(u32 *)(o + 0x1C) = 0;
            }
        }
    }

    if (out != 0) {
        return (u32)(out - o) >> 6;
    }
    if (found == 0) {
        return 0;
    }
    {
        f32 q = over_root(r64, best2);
        f32 k = float_of(0x3C800000u);
        Vec push = vsub(center, best_hit);
        Vec *g = (Vec *)D_00239740;

        best_hit = vscale(best_hit, k);
        best_a = vscale(best_a, k);
        best_b = vscale(best_b, k);
        best_c = vscale(best_c, k);
        best_hit.w = VF_W(25);
        best_n.w = VF_W(26);
        best_a.w = VF_W(27);
        best_b.w = VF_W(28);
        best_c.w = VF_W(29);
        g[2] = best_hit;
        g[4] = best_n;
        g[5] = best_a;
        g[6] = best_b;
        g[7] = best_c;
        *(u32 *)(D_00239740 + 0x18) = 0;
        *(u32 *)(D_00239740 + 0x1C) = found;
        push = vscale(push, q);
        push = vscale(push, k);
        push = vadd(push, best_hit);
        push.w = last_w;
        g[3] = push;
    }
    return 1;
}

/* The sphere against the first mesh list. */
s32 func_00444710(f32 *pos, u8 *out, f32 radius) {
    return collide(pos, out, radius, D_00221340);
}

/* The sphere against the second mesh list. */
s32 func_00444CA8(f32 *pos, u8 *out, f32 radius) {
    return collide(pos, out, radius, D_00221344);
}

/* A piece of the list whose sphere the box of the segment meets, by halfwords: `lo` and `hi` are the box, in
 * 1/64 units, and the piece's sphere is grown the other way. */
static s32 near_box(const u16 *sphere, const u16 *lo, const u16 *hi) {
    s32 i;

    for (i = 0; i < 3; i++) {
        s32 r = sphere[3];
        s32 from = sphere[i] - r, to = sphere[i] + r;

        if (from < 0) {
            from = 0;
        }
        if (to > 0xFFFF) {
            to = 0xFFFF;
        }
        if (from > hi[i] || to < lo[i]) {
            return 0;
        }
    }
    return 1;
}

/* The segment from `start` to `stop` against a list: keeps the nearest crossing from a triangle's front in the
 * collision globals and returns 1, or returns 0. */
static s32 cross_pieces(const Vec *start, const Vec *stop, u8 *list) {
    Vec a, b, along, best_hit, best_n, best_a, best_b, best_c;
    f32 best = 0.0f + 1.0f;
    s32 found = 0, count, i;
    u32 n = 0, k;
    u16 lo[3], hi[3];
    u8 *piece;

    if (list == 0) {
        return 0;
    }
    a = vscale(*start, 64.0f);
    b = vscale(*stop, 64.0f);
    along = vsub(b, a);
    lo[0] = (u16)(s32)vmin(a.x, b.x);
    lo[1] = (u16)(s32)vmin(a.y, b.y);
    lo[2] = (u16)(s32)vmin(a.z, b.z);
    hi[0] = (u16)(s32)vmax(a.x, b.x);
    hi[1] = (u16)(s32)vmax(a.y, b.y);
    hi[2] = (u16)(s32)vmax(a.z, b.z);
    best_hit = best_n = best_a = best_b = best_c = a;

    piece = list + 0x10;
    for (count = *(s32 *)list; count > 0; count--, piece += 0x10) {
        if (near_box((const u16 *)piece, lo, hi)) {
            CANDIDATES[n++] = (u32)piece;
        }
    }
    n &= 0x3FF;

    for (k = 0; k != n; k++) {
        Group *g = (Group *)CANDIDATES[k];
        u32 *face, *end;

        load_verts(g, lo, hi);
        face = (u32 *)(g->data + g->verts * 8);
        end = face + g->faces;
        for (; face != end; face++) {
            Vert *va = &VERTS[*face & 0xFF];
            Vert *vb = &VERTS[(*face >> 8) & 0xFF];
            Vert *vc = &VERTS[(*face >> 16) & 0xFF];
            Vec v0, e1, e2, normal, hit, s0, s1, s2;
            f32 before, after, t;

            if ((s32)(va->out & vb->out & vc->out) > 0) {
                continue;
            }
            v0 = *(Vec *)va;
            e1 = vsub(*(Vec *)vb, v0);
            e2 = vsub(*(Vec *)vc, v0);
            normal = vcross(e2, e1);
            before = vdot(vsub(v0, a), normal);
            after = vdot(vsub(v0, b), normal);
            t = before / vdot(along, normal);
            if (bits(before) >= 0 || bits(after) <= 0 || bits(t) <= 0) {
                continue;
            }
            hit = vmadd(vscale(vsub(a, v0), 1.0f), along, t);
            s0 = vmul(vcross(hit, e1), normal);
            s1 = vmul(vcross(e2, hit), normal);
            s2 = vmul(vcross(vsub(hit, e1), vsub(e2, e1)), normal);
            if (bits(s0.x + s0.y + 1.0f * s0.z) < 0 || bits(s1.x + s1.y + 1.0f * s1.z) < 0 ||
                bits(s2.x + s2.y + 1.0f * s2.z) < 0 || bits(best - t) <= 0) {
                continue;
            }
            found = 1;
            best = 0.0f + t;
            best_hit = vadd(hit, v0);
            best_n = normal;
            best_a = v0;
            best_b = vadd(e1, v0);
            best_c = vadd(e2, v0);
        }
    }

    if (found) {
        Vec *g = (Vec *)D_00239740;
        f32 unit = float_of(0x3C800000u);

        best_hit = vscale(best_hit, unit);
        best_a = vscale(best_a, unit);
        best_b = vscale(best_b, unit);
        best_c = vscale(best_c, unit);
        best_hit.w = VF_W(25);
        best_n.w = VF_W(26);
        best_a.w = VF_W(27);
        best_b.w = VF_W(28);
        best_c.w = VF_W(29);
        g[2] = best_hit;
        g[4] = best_n;
        g[5] = best_a;
        g[6] = best_b;
        g[7] = best_c;
        *(u32 *)(D_00239740 + 0x18) = 0;
        *(u32 *)(D_00239740 + 0x1C) = 0;
    }
    return found;
}

/* The segment against the second mesh list. (Nothing calls the same for the first, 0x00444330.) */
s32 func_00444C98(Vec *start, Vec *stop) {
    return cross_pieces(start, stop, D_00221344);
}
