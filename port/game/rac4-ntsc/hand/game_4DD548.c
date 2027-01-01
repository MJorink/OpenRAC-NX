/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The list of the shapes that cast shadows (hand-written VU0 assembly), in C: Up Your Arsenal's func_003D1708 with
 * the joints a moby keeps, no shape left out, and another header. In hostgen.json "ps2_float". */
#include "common.h"

typedef struct {
    f32 x, y, z, w;
} Vec;

/* What the routine reads of a moby. */
typedef struct {
    u8 pad00[0x10];
    Vec place;
    u8 pad20[4];
    u8 *class_;
    u8 pad28[0x36 - 0x28];
    u16 flags;
    u8 pad38[0x58 - 0x38];
    u32 joints;
    u8 pad5C[0x70 - 0x5C];
    f32 scale;
    u8 pad74[3];
    s8 axis; /* which of the table's axes its ground has; with FROM_MOBY 0 is its own z */
    f32 height;
    u32 extra;
    u8 pad80[0xC0 - 0x80];
    Vec rows[3];
} Moby;

#define FROM_MOBY 0x40

typedef struct {
    Moby *moby;
    u16 scale; /* 12 fraction bits */
    u16 id;
} Listed;

typedef struct {
    s32 count, id;
    f32 height;
    u32 extra;
    Vec axis, other;
} Header;

extern s32 D_00221444;     /* the number of listed mobys */
extern Listed D_00265BE0[];
extern Vec D_00242780[];

#define VEC(at) (*(Vec *)(at))
#define WORD(at) (*(s32 *)(at))
#define HALF(at) (*(u16 *)(at))

/* p, but for its w, by three rows and a place. */
static Vec moved(const Vec *row, Vec place, Vec p) {
    Vec r = p;

    r.x = row[0].x * p.x + row[1].x * p.y + row[2].x * p.z + place.x * 1.0f;
    r.y = row[0].y * p.x + row[1].y * p.y + row[2].y * p.z + place.y * 1.0f;
    r.z = row[0].z * p.x + row[1].z * p.y + row[2].z * p.z + place.z * 1.0f;
    return r;
}

static Vec scaled(Vec p, f32 s) {
    p.x = p.x * s;
    p.y = p.y * s;
    p.z = p.z * s;
    p.w = p.w * s;
    return p;
}

static Vec negated(Vec v) {
    v.x = 0.0f - v.x;
    v.y = 0.0f - v.y;
    v.z = 0.0f - v.z;
    v.w = 1.0f - v.w;
    return v;
}

/* Moves p away from `from` by their difference times a fraction with 12 bits, which is negative. */
static Vec longer(Vec p, Vec from, s32 fraction) {
    f32 t = (f32)(-fraction * 16) / 4096.0f;

    p.x = p.x + (p.x - from.x) * t;
    p.y = p.y + (p.y - from.y) * t;
    p.z = p.z + (p.z - from.z) * t;
    return p;
}

/* Writes for each listed moby a header and its class's points and segments in the world, then a quadword of 0.
 * It takes no more mobys when less than 0x1000 of the size bytes are left. */
void func_004DD548(u8 *out, s32 size) {
    const Listed *listed = D_00265BE0;
    s32 left = D_00221444;
    u8 *limit = out + size - 0x1000;

    do {
        Moby *moby = listed->moby;
        f32 scale = moby->scale * (1.0f / 1024.0f) * ((f32)(s32)listed->scale / 4096.0f);
        u8 *shape = *(u8 **)(moby->class_ + 0x14) - moby->class_[0xF] * 16;
        Header *header = (Header *)out;
        Vec axis, other;
        s32 count = 0;
        s32 last;

        if ((s32)(out - limit) > 0) {
            break;
        }
        if ((moby->flags & FROM_MOBY) == 0) {
            axis.x = 0.0f;
            axis.y = 0.0f;
            axis.z = 1.0f;
            axis.w = 0.0f;
            other = D_00242780[moby->axis];
        } else if (moby->axis == 0) {
            /* In w, which nobody reads, retail leaves what its register had. */
            axis.x = moby->rows[2].x;
            axis.y = moby->rows[2].y;
            axis.z = moby->rows[2].z;
            axis.w = 0.0f;
            other = negated(moby->rows[2]);
        } else {
            other = D_00242780[moby->axis];
            axis = negated(other);
        }
        header->axis = axis;
        header->id = listed->id;
        header->height = axis.x * moby->place.x + axis.y * moby->place.y + 1.0f * (axis.z * moby->place.z) +
                         1.0f * moby->height;
        header->extra = moby->extra;
        header->other = other;
        out += sizeof(Header);

        do {
            s32 kind = shape[0];

            last = shape[1];
            if (kind == 0) { /* a point */
                s32 joint = WORD(shape + 4);
                s32 tag = WORD(shape + 8);
                const Vec *row = (const Vec *)(moby->joints + joint * 64);
                Vec p = scaled(moved(row, row[3], VEC(shape + 0x10)), scale);

                p = moved(moby->rows, moby->place, p);
                WORD(out) = kind;
                WORD(out + 4) = tag;
                WORD(out + 8) = joint;
                WORD(out + 0xC) = 0;
                VEC(out + 0x10) = p;
                out += 0x20;
                shape += 0x20;
            } else { /* a segment */
                u16 first = HALF(shape + 4);
                u16 second = HALF(shape + 6);
                const Vec *row_a = (const Vec *)(moby->joints + first * 64);
                const Vec *row_b = (const Vec *)(moby->joints + second * 64);
                Vec a = scaled(moved(row_a, row_a[3], VEC(shape + 0x10)), scale);
                Vec b = scaled(moved(row_b, row_b[3], VEC(shape + 0x20)), scale);
                s32 more_a = WORD(shape + 8);
                s32 more_b = WORD(shape + 0xC);

                a = moved(moby->rows, moby->place, a);
                b = moved(moby->rows, moby->place, b);
                if (more_a < 0) {
                    a = longer(a, b, more_a);
                    more_a = 0;
                }
                if (more_b < 0) {
                    b = longer(b, a, more_b);
                    more_b = 0;
                }
                WORD(out) = kind;
                HALF(out + 0xC) = first;
                HALF(out + 0xE) = second;
                WORD(out + 4) = more_a;
                WORD(out + 8) = more_b;
                VEC(out + 0x10) = a;
                VEC(out + 0x20) = b;
                out += 0x30;
                shape += 0x30;
            }
            count++;
        } while (last == 0);
        header->count = count;
        listed++;
    } while (--left > 0);

    ((u64 *)out)[0] = 0;
    ((u64 *)out)[1] = 0;
}
