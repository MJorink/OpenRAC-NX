/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A moby's animation step (hand-written VU0 assembly), in C. In tables/ps2_float.tsv. */
#include "common.h"

/* A trigger of a sequence: the sound it starts, and its time in sixteenths of a frame. */
typedef struct {
    u16 sound;
    u16 time;
} Trigger;

typedef struct {
    u8 pad00[0x14];
    Trigger *triggers;
} Sequence;

typedef struct {
    u8 pad00[0x40];
    Sequence *sequence;
    f32 time;        /* 0x44 */
    s32 speed;       /* 0x48: a float, asked for its sign and zero only */
    u8 pad4C[9];
    u8 flags;        /* 0x55 */
    u8 pad56;
    u8 animates;     /* 0x57 */
    u8 pad58[0x14];
    u8 triggerCount; /* 0x6C */
    u8 pad6D;
    s16 sound;       /* 0x6E: the looping sound's handle, -1 for none */
} Moby;

extern s32 D_0021DDB8; /* the frame count */
extern void func_0046E470(Moby *moby);
extern s32 func_004E1F90(s32 sound, s32 flags, Moby *moby);
extern void func_0046BF30(Moby *moby);

/* Moves the animation on. The first trigger passed on the way starts its sound; without one the
 * looping sound is seen to: at once when it plays, else on one frame in four. */
void func_0046E728(Moby *moby) {
    f32 before = moby->time;

    moby->flags &= 0xFC;

    if (moby->animates) {
        func_0046E470(moby);

        if (moby->triggerCount != 0 && moby->speed > 0) {
            Trigger *trigger = moby->sequence->triggers;
            s32 from = (s32)(before * 16.0f);
            s32 to = (s32)(moby->time * 16.0f);
            s32 left = moby->triggerCount;

            do {
                if (trigger->time > from && trigger->time <= to) {
                    func_004E1F90(trigger->sound, 0, moby);
                    return;
                }
                trigger++;
            } while (--left != 0);
        }
    }

    if (moby->sound != -1 || (D_0021DDB8 & 3) == (((u32)moby >> 8) & 3)) {
        func_0046BF30(moby);
    }
}
