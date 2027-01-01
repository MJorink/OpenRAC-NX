/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Every moby a line touches, in C: hand-written VU0 assembly in the decompilation (ASM_FUNC in
 * src/game/00442EC0.c), the line query func_00441088 (game_441088.c) without the level's collision grid and with a
 * list of touches in place of the nearest. The tests against a moby's shapes are that one's. In
 * tables/ps2_float.tsv.
 * Lengths inside are in 1024ths of a unit. Flags: 1 or 8 only the mobys that take damage, 4 the other parts, 0x10 try
 * the faces marked 0x10 too, 0x20 leave out the faces of kind flags >> 8, 0x80 leave out the faces marked 0x80, 0x1000
 * both sides of a face.
 * The w lanes the disc takes from the caller's VU0 registers are zero here. */
#include "common.h"

typedef struct {
    f32 x, y, z, w;
} Vec;

typedef struct {
    u64 lo, hi;
} Quad;

#define VEC(at) (*(Vec *)((u32)(at) & ~15u))
#define QUAD(at) (*(Quad *)((u32)(at) & ~15u))
#define D(at) (*(u64 *)((u32)(at) & ~7u))
#define W(at) (*(u32 *)((u32)(at) & ~3u))
#define H(at) (*(u16 *)((u32)(at) & ~1u))
#define B(at) (*(u8 *)(u32)(at))

#define QUERY 0x00239740      /* the queries' shared state */
#define STAMP W(QUERY + 0x10) /* this query's number; negative stops queries */
#define NEXT_RECORD W(QUERY + 0x14)
#define HIT_MOBY W(QUERY + 0x18)
#define HIT_KIND W(QUERY + 0x1C)
#define HIT_POINT (QUERY + 0x20)
#define HIT_NORMAL (QUERY + 0x40)
#define OBJECTS W(0x002213F4) /* the mobys, 0x100 bytes each */
#define RECORDS 0x002397C0    /* 64 damage records of 0x40 bytes */
#define GRID 0x002480E0       /* the moby grid: u16 list's place / 32, u8 length */
#define GRID_LISTS (GRID + 0x4000)
#define CORNERS 0x70002000
#define CROSSINGS 0x70003000 /* one list for each axis, 0x200 bytes apart */
#define CELLS 0x70003800     /* the cells the line goes through, a word in every other */
#define STEPS 0x70003FFC

/* A moby touched, as the caller gets it. */
typedef struct {
    Vec hit;
    Vec normal;
    u32 moby;
    f32 along;
    u64 none;
} Touch;

/* What the line has and the nearest touch of the moby in hand. */
typedef struct {
    Vec from, to, dir;
    f32 best; /* how far along the line the touch is, 0 to 1 */
    Vec hit, n;
    u32 flags;
    s32 touched;
} Line;

static u32 float_bits(f32 value) {
    union {
        f32 f;
        u32 u;
    } bits;

    bits.f = value;
    return bits.u;
}

static f32 float_of(u32 value) {
    union {
        f32 f;
        u32 u;
    } bits;

    bits.u = value;
    return bits.f;
}

static s32 negative(f32 value) {
    return (float_bits(value) >> 31) != 0;
}

/* VU0's max and min: compare the words as sign and magnitude. */
static s32 order(f32 value) {
    s32 x = (s32)float_bits(value);

    return x < 0 ? x ^ 0x7FFFFFFF : x;
}

static f32 vmax(f32 a, f32 b) {
    return order(a) > order(b) ? a : b;
}

static f32 vmin(f32 a, f32 b) {
    return order(a) < order(b) ? a : b;
}

static f32 clamp01(f32 t) {
    return vmin(vmax(t, 0.0f), 1.0f);
}

static Vec vec(f32 x, f32 y, f32 z) {
    Vec r;

    r.x = x;
    r.y = y;
    r.z = z;
    r.w = 0.0f;
    return r;
}

static Vec vadd(Vec a, Vec b) {
    return vec(a.x + b.x, a.y + b.y, a.z + b.z);
}

static Vec vsub(Vec a, Vec b) {
    return vec(a.x - b.x, a.y - b.y, a.z - b.z);
}

static Vec vmul(Vec a, Vec b) {
    return vec(a.x * b.x, a.y * b.y, a.z * b.z);
}

static Vec vscale(Vec a, f32 s) {
    return vec(a.x * s, a.y * s, a.z * s);
}

/* a + b * s */
static Vec along(Vec a, Vec b, f32 s) {
    return vec(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s);
}

static Vec vcross(Vec a, Vec b) {
    return vec(a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y);
}

static f32 sum(Vec p) {
    f32 xy = p.x + p.y;

    return xy + 1.0f * p.z;
}

static f32 dot(Vec a, Vec b) {
    return sum(vmul(a, b));
}

/* rows * v, without a translation */
static Vec turned(const Vec *row, Vec v) {
    return vec(row[0].x * v.x + row[1].x * v.y + row[2].x * v.z,
               row[0].y * v.x + row[1].y * v.y + row[2].y * v.z,
               row[0].z * v.x + row[1].z * v.y + row[2].z * v.z);
}

/* The line against the triangles of the face words from `face` to `end`, whose corners are at
 * CORNERS relative to `origin`; from and to are the line's ends relative to it. */
static void faces(Line *l, u32 face, u32 end, Vec from, Vec to, Vec origin) {
    for (; face != end; face += 4) {
        u32 word = W(face);
        u32 pa = CORNERS + (word & 0xFF) * 16;
        u32 pb = CORNERS + (word >> 8 & 0xFF) * 16;
        u32 pc = CORNERS + (word >> 16 & 0xFF) * 16;
        u32 kind = word >> 24;
        Vec a, e1, e2, n, p, third;
        f32 above, below, t, spare;

        if ((s32)(W(pa + 0xC) & W(pb + 0xC) & W(pc + 0xC)) > 0) {
            continue;
        }
        if ((l->flags & 0x90 & kind) != 0) {
            continue;
        }
        a = VEC(pa);
        e1 = vsub(VEC(pb), a);
        e2 = vsub(VEC(pc), a);
        n = vcross(e2, e1);
        if ((l->flags & 0x20) != 0 && (((l->flags >> 8) ^ kind) & 0xF) == 0) {
            continue;
        }
        above = dot(vsub(a, from), n);
        below = dot(vsub(a, to), n);
        t = above / dot(l->dir, n);
        if ((l->flags & 0x1000) == 0 && (!negative(above) || (s32)float_bits(below) <= 0)) {
            continue;
        }
        if ((s32)(float_bits(above) ^ float_bits(below)) >= 0) {
            continue;
        }
        p.x = (from.x - a.x) * 1.0f + l->dir.x * t;
        p.y = (from.y - a.y) * 1.0f + l->dir.y * t;
        p.z = (from.z - a.z) * 1.0f + l->dir.z * t;
        a = vadd(a, origin);
        third = vcross(vsub(p, e1), vsub(e2, e1));
        spare = l->best - t;
        if (negative(sum(vmul(vcross(p, e1), n))) || negative(sum(vmul(vcross(e2, p), n))) ||
            negative(sum(vmul(third, n))) || (s32)float_bits(spare) <= 0) {
            continue;
        }
        l->touched = 1;
        l->best = 0.0f + t;
        l->hit = vadd(p, a);
        l->n = vadd(n, vec(0.0f, 0.0f, 0.0f));
    }
}

/* A moby's collision mesh, turned and sized, against the line. */
static void mesh(Line *l, u32 shape, const Vec *row, Vec origin, f32 scale) {
    Vec from = vsub(l->from, origin), to = vsub(l->to, origin);
    Vec sized[3], low, high;
    u32 at = shape + W(shape + 4) + 0x10;
    u32 corner = CORNERS;
    s32 bytes = (s32)W(shape + 0xC);
    u32 face;
    s32 i, k;

    for (i = 0; i < 3; i++) {
        sized[i] = vscale(row[i], scale);
    }
    low = vec(vmin(from.x, to.x), vmin(from.y, to.y), vmin(from.z, to.z));
    high = vec(vmax(from.x, to.x), vmax(from.y, to.y), vmax(from.z, to.z));
    face = at + W(shape + 0xC);
    do {
        u64 pair[2];

        pair[0] = D(at);
        pair[1] = D(at + 8);
        for (i = 0; i < 2; i++) {
            Vec v = vec((f32)(s16)pair[i], (f32)(s16)(pair[i] >> 16), (f32)(s16)(pair[i] >> 32));
            u32 code = 0;

            v = turned(sized, v);
            for (k = 0; k < 3; k++) {
                u32 below = float_bits((&v.x)[k] - (&low.x)[k]) >> 31;
                u32 over = float_bits((&high.x)[k] - (&v.x)[k]) >> 31;

                code |= (below | over << 1) << (k * 8);
            }
            v.w = float_of(code);
            VEC(corner) = v;
            corner += 16;
        }
        at += 0x10;
        bytes -= 0x10;
    } while (bytes > 0);
    faces(l, face, face + W(shape + 8), from, to, origin);
}

/* The line against a sphere (w: its radius). */
static void sphere(Line *l, Vec centre) {
    Vec dir = vsub(l->to, l->from);
    Vec rel = vsub(centre, l->from);
    f32 a = dot(dir, dir);
    f32 along_dir = dot(rel, dir);
    f32 apart = dot(rel, rel);
    f32 radius2 = centre.w * centre.w;
    f32 t, b, c, disc, miss;
    Vec near, gap;

    t = along_dir / a;
    t = clamp01(0.0f + t);
    near = along(vadd(l->from, vec(0.0f, 0.0f, 0.0f)), dir, t);
    gap = vsub(near, centre);
    miss = gap.x * gap.x - radius2;
    miss = miss + 1.0f * (gap.y * gap.y);
    miss = miss + 1.0f * (gap.z * gap.z);
    if ((s32)float_bits(miss) > 0) {
        return;
    }
    b = along_dir + along_dir;
    c = apart - radius2;
    disc = b * b - 4.0f * a * c;
    disc = vmax(disc, 0.0f);
    disc = __builtin_sqrtf(__builtin_fabsf(disc));
    t = (0.0f - b) + disc;
    t = t / (a + a);
    t = 0.0f - t;
    t = vmin(vmax(t, 0.0f), 1.0f);
    near = along(vadd(l->from, vec(0.0f, 0.0f, 0.0f)), dir, t);
    if ((s32)float_bits(l->best - t) <= 0) {
        return;
    }
    l->touched = 1;
    l->best = 0.0f + t;
    l->hit = vadd(vec(0.0f, 0.0f, 0.0f), near);
    l->n = vadd(vec(0.0f, 0.0f, 0.0f), vsub(near, centre));
}

/* The line against the capsule from `base` along `axis`: the sphere of it that the line comes to
 * first is tried. */
static void capsule(Line *l, Vec base, Vec axis, f32 radius) {
    Vec d = l->dir;
    Vec zero = vec(0.0f, 0.0f, 0.0f);
    f32 radius2 = (0.0f + radius) * (0.0f + radius);
    Vec normal = vcross(axis, d);
    Vec size = vmul(normal, normal);
    Vec point;
    f32 t;

    if (negative(size.x - 1.0f) && negative(size.y - 1.0f) && negative(size.z - 1.0f)) {
        /* the line runs along the axis */
        point = l->from;
    } else {
        Vec by_line = vcross(d, normal);
        Vec by_axis = vcross(axis, vcross(d, axis));
        f32 length = sum(size);
        f32 s = dot(by_line, vsub(l->from, base)) / length;
        f32 u = dot(by_axis, vsub(base, l->from)) / length;
        Vec on_axis = along(vadd(base, zero), axis, s);
        Vec on_line = along(vadd(l->from, zero), d, u);
        Vec gap = vsub(on_line, on_axis);
        Vec unit_axis, unit_line;
        f32 over, cosine, h;

        gap = vmul(gap, gap);
        over = (0.0f - radius2) + gap.x;
        over = over + 1.0f * gap.y;
        over = over + 1.0f * gap.z;
        if (!negative(over)) {
            return;
        }
        over = 0.0f - over;
        unit_axis = vscale(axis, 1.0f / __builtin_sqrtf(__builtin_fabsf(dot(axis, axis))));
        unit_line = vscale(d, 1.0f / __builtin_sqrtf(__builtin_fabsf(dot(d, d))));
        cosine = dot(unit_axis, unit_line);
        h = over / (1.0f - cosine * cosine);
        h = vmax(0.0f + h, 0.0f);
        h = __builtin_sqrtf(__builtin_fabsf(h));
        point = vsub(on_line, vscale(unit_line, h));
        if (negative(dot(vsub(point, l->from), d))) {
            point = l->from;
        }
    }
    t = dot(vsub(point, base), axis) / dot(axis, axis);
    t = clamp01(0.0f + t);
    base = vadd(base, vscale(axis, t));
    base.w = radius + 0.0f;
    sphere(l, base);
}

/* A moby's list of spheres and capsules. */
static void parts(Line *l, u32 moby, u32 shape, u32 joints, const Vec *row, Vec origin, f32 scale) {
    u32 part = shape + 0x10;
    u32 mask = W(moby + 0x9C);
    u32 wanted = ((l->flags & 4) == 0) + 1;
    s32 tags = 0;

    while (tags >= 0) {
        u32 off = mask & 1;
        u32 now = part;
        s32 type;

        mask >>= 1;
        tags = (s16)H(now + 2);
        type = (s8)B(now);
        part += 0x20;
        if (off != 0 || (wanted & (u32)tags) == 0) {
            continue;
        }
        if (type == 1) {
            Vec v = VEC(now + 0x10);
            Vec p = vadd(turned(row, vscale(v, scale)), origin);

            p.w = v.w * scale;
            sphere(l, p);
        } else if (type == 2) {
            Vec v = VEC(joints + W(now + 4) * 64 + 0x30);
            Vec ofs = VEC(now + 0x10);
            f32 w = VEC(now).w * scale;
            Vec p = vadd(turned(row, vscale(vadd(v, ofs), scale)), origin);

            p.w = w;
            sphere(l, p);
        } else if (type == 3) {
            Vec v = VEC(now + 0x10);
            f32 height = VEC(now).y * scale;
            Vec base = turned(row, vscale(v, scale));

            base = vec(base.x + origin.x * 1.0f, base.y + origin.y * 1.0f, base.z + origin.z * 1.0f);
            capsule(l, base, vscale(row[2], height), v.w * scale);
        } else {
            Vec p = vscale(VEC(joints + (s16)H(now + 4) * 64 + 0x30), scale);
            Vec q = vscale(VEC(joints + (s16)H(now + 6) * 64 + 0x30), scale);
            f32 radius = VEC(now).w * scale;

            p = turned(row, p);
            q = turned(row, q);
            capsule(l, vadd(p, origin), vsub(q, p), radius);
        }
    }
}

/* Where the line crosses from one 16-unit cell to the next on an axis, how far along it is: the 80th and what comes
 * after it are left out, though it is counted. The crossings are worked out as if cells were four units wide.
 * Returns the step (1 or -1) and counts the crossings. */
static s32 crossings(u32 list, s32 cell, s32 last, f32 from, f32 length, s32 *count) {
    f32 inverse = 1.0f / length;
    s32 step = 1;
    s32 left = 80;

    if (last - cell < 0) {
        cell++;
        last++;
        step = -1;
    }
    while (cell != last) {
        f32 t = (f32)((cell + step) << 12);
        s32 bits;

        cell += step;
        t = (t - from) * inverse;
        (*count)++;
        if (--left <= 0) {
            break;
        }
        bits = (s32)float_bits(t);
        bits = bits < 0x3F800000 ? bits : 0x3F800000;
        W(list) = bits > 0 ? bits : 0;
        list += 4;
    }
    W(list) = 0x50000000;
    return step;
}

/* Lists the 16-unit cells the line goes through, in order; the cell is the second word of each entry. */
static void walk(const Line *l, const s32 *first, const s32 *last) {
    u32 cell = (first[0] & 0xFFFF) | first[1] << 16;
    u32 to = CELLS;
    s32 count = 0;

    W(CELLS) = 0;
    W(CELLS + 4) = cell;
    if (first[0] != last[0] || first[1] != last[1]) {
        u32 lx = CROSSINGS, ly = CROSSINGS + 0x200;
        s32 sx, sy;

        H(STEPS) = crossings(lx, first[0], last[0], l->from.x, l->dir.x, &count);
        H(STEPS + 2) = crossings(ly, first[1], last[1], l->from.y, l->dir.y, &count);
        sx = (s8)B(STEPS);
        sy = (s8)B(STEPS + 2) << 16;
        for (; count > 0; count--) {
            to += 8;
            if ((s32)(W(ly) - W(lx)) >= 0) {
                cell += sx;
                lx += 4;
            } else {
                cell += sy;
                ly += 4;
            }
            W(to + 4) = cell;
        }
    }
    W(to + 0xC) = 0xFFFFFFFF;
}

/* The damage record of the moby touched, from the caller's. */
static void give_damage(u32 moby, Vec hit, u32 damage) {
    u32 next = NEXT_RECORD;
    u32 record = RECORDS + (next << 6);
    u32 old = 0;
    Quad first, second;
    u64 third;
    s32 held;

    if ((H(moby + 0x34) & 0x4000) == 0) {
        return;
    }
    held = (s8)B(moby + 0x2C);
    if (held >= 0) {
        u32 had = RECORDS + (held << 6);

        if (W(had + 0x3C) == moby) {
            s32 spare = (s32)W(had + 0x2C) - (s32)W(damage + 0x1C);

            old = W(had + 0x24);
            if (spare >= 0) {
                W(had + 0x24) = old | W(damage + 0x14);
                return;
            }
        }
    }
    NEXT_RECORD = (next + 1) & 0x3F;
    B(moby + 0x2C) = (u8)next;
    first = QUAD(damage);
    second = QUAD(damage + 0x10);
    third = D(damage + 0x20);
    old |= W(damage + 0x14);
    VEC(record) = hit;
    QUAD(record + 0x10) = first;
    QUAD(record + 0x20) = second;
    D(record + 0x30) = third;
    W(record + 0x38) = W(damage + 0x28);
    W(record + 0x24) = old;
    W(record + 0x3C) = moby;
}

/* Tries one moby; 1 when the line touches it, the nearest touch in the line. */
static s32 touches(Line *l, u32 moby, Vec unit, u32 stamp) {
    Vec bound = VEC(moby), near, row[3], origin;
    f32 miss, scale;
    u32 shape = W(moby + 0x98);

    if ((l->flags & 9) != 0 && (H(moby + 0x34) & 0x4000) == 0) {
        return 0;
    }
    near = along(vadd(l->from, vec(0.0f, 0.0f, 0.0f)), l->dir, clamp01(dot(vsub(bound, l->from), unit)));
    near = vsub(near, bound);
    near = vmul(near, near);
    miss = near.x - bound.w * bound.w;
    miss = miss + 1.0f * near.y;
    miss = miss + 1.0f * near.z;
    if ((s32)float_bits(miss) > 0 || shape == 0 || W(moby + 0xA0) == stamp) {
        return 0;
    }
    W(moby + 0xA0) = stamp;

    l->best = 0.0f + 1.0f;
    l->touched = 0;
    origin = VEC(moby + 0x10);
    origin = vec(origin.x * 1024.0f, origin.y * 1024.0f, origin.z * 1024.0f);
    row[0] = VEC(moby + 0xC0);
    row[1] = VEC(moby + 0xD0);
    row[2] = VEC(moby + 0xE0);
    scale = float_of(W(moby + 0x70));
    if (W(shape + 0xC) != 0 && (s32)W(moby + 0x9C) >= 0) {
        mesh(l, shape, row, origin, scale);
    }
    if (W(shape + 4) != 0) {
        parts(l, moby, shape, W(moby + 0x58), row, origin, scale);
    }
    return l->touched;
}

/* Lists in `out` the mobys the line from..to touches, `ignore` left out, and returns how many; `damage`, if any, is the
 * record to give each of them. The single queries' hit is cleared. */
s32 func_00442EC0(Vec *from, Vec *to, u32 flags, u32 ignore, u32 damage, Touch *out) {
    Line l;
    Vec a = VEC(from), b = VEC(to), unit;
    s32 first[2], last[2];
    s32 stamp = (s32)STAMP;
    s32 count = 0;
    u32 entry;

    if (stamp >= 0) {
        l.from = vec(a.x * 1024.0f, a.y * 1024.0f, a.z * 1024.0f);
        l.to = vec(b.x * 1024.0f, b.y * 1024.0f, b.z * 1024.0f);
        l.dir = vsub(l.to, l.from);
        l.flags = flags ^ 0x10; /* from here on set: leave the faces so marked out */
        first[0] = (s32)l.from.x;
        first[1] = (s32)l.from.y;
        last[0] = (s32)l.to.x;
        last[1] = (s32)l.to.y;
        stamp += 1;
        STAMP = stamp;
    }

    /* A line with no length but in height touches nothing. */
    if (stamp >= 0 && (first[0] != last[0] || first[1] != last[1])) {
        first[0] = (u32)first[0] >> 14;
        first[1] = (u32)first[1] >> 14;
        last[0] = (u32)last[0] >> 14;
        last[1] = (u32)last[1] >> 14;
        walk(&l, first, last);
        unit = vscale(l.dir, 1.0f / dot(l.dir, l.dir));

        for (entry = CELLS;; entry += 8) {
            s32 at = (s16)H(entry + 4) << 2 | (s16)H(entry + 6) << 8;
            u32 run, end;

            if (at < 0) {
                break;
            }
            run = GRID_LISTS + H(GRID + at) * 32;
            end = run + B(GRID + at + 2) * 2;
            W(entry) = end;
            for (; run != end; run += 2) {
                u32 moby = OBJECTS + (H(run) << 8);

                if (moby == ignore || !touches(&l, moby, unit, stamp)) {
                    continue;
                }
                l.hit = vscale(l.hit, 1.0f / 1024.0f);
                out->hit = l.hit;
                out->normal = l.n;
                out->moby = moby;
                out->along = l.best;
                out->none = 0;
                out++;
                count++;
                if (damage != 0) {
                    give_damage(moby, l.hit, damage);
                }
            }
        }
    }

    QUAD(HIT_POINT).lo = QUAD(HIT_POINT).hi = 0;
    QUAD(HIT_NORMAL).lo = QUAD(HIT_NORMAL).hi = 0;
    HIT_MOBY = 0;
    HIT_KIND = 0;
    return count;
}
