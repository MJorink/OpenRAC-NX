/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The list that uploads the textures of the frame's objects, in C: hand-written assembly in the original
 * (src/overlays/shared/L00_006735D8.c), Up Your Arsenal's func_003DCBF0 (rac3-pal/hand/frontbin_3D9E28_uploads.c)
 * but for an upload's size, half as many pixels a side of twice the bytes, and the end of the texture memory.
 * It marks which entries of a table the live objects use, then writes a GIF upload packet for each marked one.
 * The port sends no list (host/dma.c); the destinations are what the objects' own packets are given. */
#include "common.h"

/* A 128-bit quadword, as lq and sq move it. */
typedef struct {
    u64 lo, hi;
} Quad;

extern u32 D_L00_00222DD4;      /* number of objects */
extern u32 D_L00_00222E1C;      /* number of table entries */
extern u32 D_L00_00222EE0;      /* where the next packet is written */
extern Quad D_L00_0021F6B0[5];  /* the packet's template quadwords */
extern u32 D_L00_00331700[];    /* per object: far distance */
extern u32 D_L00_00331900[];    /* out: the objects in use, ended by -1 */
extern u8 D_L00_00331B00[][16]; /* per object: the entries it uses, ended by 0xFF */
extern u32 D_L00_00330F00[];    /* per entry: size (top 4 bits, log2) and address */
extern u16 D_L00_00331300[][2]; /* out, per entry: the two uploads' destinations */

#define SPR_DISTANCE ((u32*)0x70003000) /* per object: distance, 0x7FFFFFFF when unused */
#define SPR_USED ((u8*)0x70003E00)      /* per entry: 1 = used, 2 = near too */

static void put_quad(u32 at, Quad q) {
    *(Quad*)(at & ~15u) = q;
}

static void put_word(u32 at, u32 value) {
    *(u32*)(at & ~3u) = value;
}

/* The start of one upload packet: the template, the destination and the image's dimensions. */
static void put_header(u32 at, const Quad* head, u32 dest, s32 shift) {
    Quad zero = {0, 0};
    u32 side;

    put_quad(at, head[0]);
    put_quad(at + 16, head[1]);
    put_quad(at + 32, head[2]);
    put_quad(at + 48, head[3]);
    put_quad(at + 64, zero);
    put_quad(at + 80, head[4]);
    put_word(at + 72, 0x53);
    *(u16*)((at + 36) & ~1u) = dest;
    if (shift - 7 > 0) {
        *(u8*)(at + 38) = 1 << ((shift - 7) & 31);
    }
    *(u8*)(at + 39) = 0;
    side = (1u << (shift & 31)) >> 1;
    put_word(at + 48, side);
    put_word(at + 52, side);
}

/* The end of one upload packet: the image tag and the reference to `quads` quadwords at
 * `source`. */
static void put_data(u32 at, u32 source, u32 quads) {
    Quad zero = {0, 0};

    put_word(at + 80, 0x8000 + quads);
    put_quad(at + 96, zero);
    put_word(at + 100, source);
    put_word(at + 96, 0x30000000 + quads);
}

/* Builds the upload packets for the textures in use, the destinations starting at `base` >> 8.
 * Returns the end of the destinations used, shifted back. */
s32 func_L00_006735D8(u32 base) {
    u32 count = D_L00_00222DD4;
    u32 dest = base >> 8;
    u32 at = D_L00_00222EE0;
    u32* out = D_L00_00331900;
    u32 i, entry, end;
    Quad head[5];
    Quad zero = {0, 0};

    for (i = 0; i < 16; i++) {
        ((Quad*)SPR_USED)[i] = zero;
    }

    for (i = 0; i != count; i++) {
        s32 distance = SPR_DISTANCE[i];
        u32 limit = D_L00_00331700[i];
        u8* list;
        u32 flag;

        if (distance == 0x7FFFFFFF) {
            continue;
        }
        *out = i;
        if ((s32)((limit << 1) - distance) <= 0) {
            continue;
        }
        flag = (s32)(limit - distance) <= 0 ? 1 : 3;
        out++;
        for (list = D_L00_00331B00[i]; *list != 0xFF; list++) {
            SPR_USED[*list] |= flag;
        }
    }
    *out = -1;

    for (i = 0; i < 5; i++) {
        head[i] = D_L00_0021F6B0[i];
    }

    end = (u32)SPR_USED + D_L00_00222E1C;
    for (entry = 0; (u32)SPR_USED + entry != end; entry++) {
        u32 flags = SPR_USED[entry];
        u32 word = D_L00_00330F00[entry];
        u32 source = word & 0x0FFFFFFF;
        s32 shift = word >> 28;
        u32 area, quads;

        *(u32*)D_L00_00331300[entry] = 0;
        if (flags == 0) {
            continue;
        }

        /* The full size, only for a near texture. */
        if (flags & 2) {
            put_header(at, head, dest, shift);
            area = (1u << (shift & 31)) << (shift & 31);
            quads = area >> 4;
            put_data(at, source, quads);
            put_word(at + 108, 0x50000000 + quads);
            D_L00_00331300[entry][0] = dest;
            dest += quads >> 4;
            at += 0x70;
            if ((s32)(dest - 0x4000) > 0) {
                at -= 0x70;
                break;
            }
        }

        /* The half size, which follows it. */
        shift--;
        put_header(at, head, dest, shift);
        area = (1u << (shift & 31)) << (shift & 31);
        quads = area >> 4;
        put_data(at, source + (area << 2), quads);
        put_word(at + 108, 0x50000000 + quads);
        D_L00_00331300[entry][1] = dest;
        dest += quads >> 4;
        at += 0x70;
        if ((s32)(dest - 0x4000) > 0) {
            at -= 0x70;
            break;
        }
    }

    D_L00_00222EE0 = at;

    return dest << 8;
}
