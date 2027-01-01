/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A new particle (hand-written assembly in the original, src/game/00490968.c), in C: Up Your Arsenal's
 * func_003CD4C0 (rac3-pal/hand/boot_3CD4C0.c) with a counter that lets only every fourth call have one.
 * Particles are 0x40 bytes; byte 0 is the type. A bitmap has one bit per used slot. */
#include "common.h"
#include "vu0.h"

#define PARTICLE_COUNT 0x800
#define PARTICLE_SIZE 0x40

extern u8 *D_002214E0;  /* the particles */
extern s32 D_002214E4;  /* where the search for a free slot starts */
extern s32 D_002214E8;  /* the highest used slot */
extern s32 D_002214EC;  /* how many are used */
extern s32 D_0021F398;  /* counts the calls while few particles are wanted; negative when it is off */
extern u8 D_002700C0[]; /* the used bitmap */

/* Takes a free slot, clears it and gives it the type; null when the pool is full, and for three calls of
 * four while D_0021F398 counts. */
void *func_00490968(s32 type) {
    s32 slot = D_002214E4;
    u8 *bitmap = D_002700C0;
    s32 high = D_002214E8;
    u8 *pool;
    u8 *particle;
    s32 next;
    s32 count;

    if (D_0021F398 >= 0) {
        D_0021F398 = (D_0021F398 + 1) & 3;
        if (D_0021F398 != 0) {
            return 0;
        }
    }

    pool = D_002214E0;

    if (slot >= PARTICLE_COUNT) {
        return 0;
    }

    bitmap[(u32)slot >> 3] |= 1 << (slot & 7);
    next = slot + 1;

    /* The next free slot: below the highest used one, searched from the start of its byte. */
    if (slot - high <= 0) {
        u32 byte = (u32)next >> 3;

        next = byte << 3;

        while (next < PARTICLE_COUNT) {
            u8 used = bitmap[byte];
            u32 mask = 1;

            while ((mask & 0xFF) != 0 && (used & mask) != 0) {
                mask <<= 1;
                next++;
            }

            if ((mask & 0xFF) != 0) {
                break;
            }

            byte++;
        }
    }

    D_002214E4 = next;
    high = high > slot ? high : slot;
    count = D_002214EC;
    D_002214E8 = high;
    D_002214EC = count + 1;

    particle = pool + slot * PARTICLE_SIZE;
    qzero((u32)particle & ~15);
    qzero(((u32)particle + 0x10) & ~15);
    qzero(((u32)particle + 0x20) & ~15);
    qzero(((u32)particle + 0x30) & ~15);
    particle[0] = type;
    return particle;
}
