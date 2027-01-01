/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's steps between a moby's joint programs (hand-written assembly in the decompilation), in C: the joints set
 * to the class's rest pose, the choice of those a layer reaches, and the poses that were packed for later. The joints lie
 * in the scratchpad, 0x40 bytes each, as host/moby_anim.c describes them. In "ps2_float". */
#include "common.h"

#define JOINTS 0x70000000u
#define PACKED 0x70002000u /* what was sent to the scratchpad: the rest translations, or a packed pose */
#define JOINT_SIZE 0x40
#define SKIPPED 0x3D /* a joint's byte: 1 when a layer leaves it alone */

#define SCALE_ONE 268435456.0f   /* 2^28: a scale's 1, 0x1000 in a word's upper half */
#define TRANSLATION_ONE 65536.0f /* a translation's unit in the same form */

/* The scratchpad's DMA channels: from it, and to it. */
#define SPR_FROM_CHCR (*(volatile u32 *)0x1000D000)
#define SPR_FROM_MADR (*(volatile u32 *)0x1000D010)
#define SPR_FROM_QWC (*(volatile u32 *)0x1000D020)
#define SPR_FROM_SADR (*(volatile u32 *)0x1000D080)
#define SPR_TO_CHCR (*(volatile u32 *)0x1000D400)
#define SPR_TO_MADR (*(volatile u32 *)0x1000D410)
#define SPR_TO_QWC (*(volatile u32 *)0x1000D420)
#define SPR_TO_SADR (*(volatile u32 *)0x1000D480)
#define SPR_START 0x100

typedef struct {
    f32 rotation[4];
    f32 scale[4];
    f32 translation[4];
    f32 rest[4]; /* the translation at rest; its last word holds the parent and SKIPPED */
} Joint;

/* moby_anim_rest_pose: no rotation, a scale of 1 and the class's own translations, for `count` joints. */
void func_0046DAF8(s32 count) {
    Joint *joint = (Joint *)JOINTS;
    f32 *rest = (f32 *)PACKED;

    do {
        s32 i;

        for (i = 0; i < 3; i++) {
            f32 v = rest[i] * TRANSLATION_ONE;

            joint->rotation[i] = 0.0f;
            joint->scale[i] = SCALE_ONE;
            joint->translation[i] = v;
            joint->rest[i] = v;
        }
        joint->rotation[3] = 1.0f;
        joint->scale[3] = 0.0f;
        /* Bytes, not a number. */
        *(u32 *)&joint->translation[3] = *(u32 *)&rest[3];
        *(u32 *)&joint->rest[3] = *(u32 *)&rest[3];
        rest += 4;
        joint++;
    } while (--count != 0);
}

/* Where a list of joints' numbers starts: they rise, and -1 ends them. */
static s8 *numbers(u16 *list) {
    return (s8 *)list + list[0] + 4;
}

/* moby_anim_choose_joints: a layer reaches the joints of `list`, among `count` from `first` on, and those of `more`;
 * with no list it reaches all `count`. The one behind the last is never reached. The console's copy of the marks in VU0's
 * memory is left out: the programs that read it are host/moby_anim.c, which reads these. */
void func_0046DB80(s32 first, s32 count, u16 *list, u16 *more) {
    u8 *skipped = (u8 *)(JOINTS + SKIPPED);
    s32 end = first + count;
    s32 joint = first;
    s8 *next;

    if (list == 0) {
        do {
            skipped[joint * JOINT_SIZE] = 0;
        } while (++joint != end);
        skipped[end * JOINT_SIZE] = 1;
        return;
    }

    next = numbers(list);
    do {
        skipped[joint * JOINT_SIZE] = *next != joint;
        if (*next == joint) {
            next++;
        }
    } while (++joint != end);
    skipped[end * JOINT_SIZE] = 1;

    if (more != 0) {
        for (next = numbers(more); *next >= 0; next++) {
            skipped[*next * JOINT_SIZE] = 0;
        }
    }
}

/* A joint's value as the upper half of a word: what is left of it after this sum is the sum's lower half. */
static u16 packed(f32 value) {
    union {
        f32 f;
        u32 u;
    } sum;

    sum.f = value + 824633720832.0f; /* 1.5 * 2^39 */
    return sum.u;
}

/* moby_anim_pack_pose: `count` joints' rotations, scales and translations packed to halfwords in place, 0x20 bytes a
 * joint, and sent to `out`. */
void func_0046E810(void *out, s32 count) {
    Joint *joint = (Joint *)JOINTS;
    u16 *to = (u16 *)JOINTS;
    s32 n;

    SPR_FROM_SADR = 0;
    SPR_FROM_QWC = count * 2;
    SPR_FROM_MADR = (u32)out;

    for (n = 0; n < count; n++) {
        Joint pose = joint[n];
        s32 i;

        for (i = 0; i < 4; i++) {
            to[i] = packed(pose.rotation[i]);
            to[4 + i] = packed(pose.scale[i]);
            to[8 + i] = packed(pose.translation[i]);
            to[12 + i] = 0;
        }
        to += 16;
    }

    SPR_FROM_CHCR = SPR_START;
}

/* moby_anim_blend_pose: a packed pose blended over `count` joints by `weight`, the rotations the short way round. */
void func_0046E8A8(void *pose, s32 count, f32 weight) {
    Joint *joint = (Joint *)JOINTS;
    s16 *from = (s16 *)PACKED;
    f32 rest = 1.0f - weight;

    if (count == 0) {
        return;
    }

    SPR_TO_SADR = PACKED;
    SPR_TO_QWC = count * 2;
    SPR_TO_MADR = (u32)pose;
    SPR_TO_CHCR = SPR_START;
    while (SPR_TO_CHCR & SPR_START) {
    }

    do {
        f32 rotation[4];
        union {
            f32 f;
            s32 s;
        } dot;
        s32 i;

        for (i = 0; i < 4; i++) {
            rotation[i] = (f32)(from[i] << 16);
        }
        dot.f = rotation[1] * joint->rotation[1] + rotation[0] * joint->rotation[0];
        dot.f = dot.f + rotation[2] * joint->rotation[2];
        dot.f = dot.f + rotation[3] * joint->rotation[3];

        for (i = 0; i < 4; i++) {
            f32 kept = joint->rotation[i] * rest;

            joint->rotation[i] = dot.s < 0 ? kept - rotation[i] * weight : kept + rotation[i] * weight;
            joint->scale[i] = joint->scale[i] * rest + (f32)(from[4 + i] << 16) * weight;
            joint->translation[i] = joint->translation[i] * rest + (f32)(from[8 + i] << 16) * weight;
        }
        from += 16;
        joint++;
    } while (--count != 0);
}
